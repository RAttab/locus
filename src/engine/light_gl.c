/* light_gl.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// OpenGL 4.5 DSA resource management and pass execution for 2D HDR lighting,
// max-height mip pyramid, cached R8 contact AO, and RGBA16F lightmap caching.
// See algos/lighting.html (Sections 4, 5, 6.2.1, 6.4).


// -----------------------------------------------------------------------------
// gl state & buffer helpers
// -----------------------------------------------------------------------------

struct light_gl_saved
{
    GLint draw_fbo;
    GLint vp[4];
    bool scissor;
};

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

    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindTextureUnit(2, 0);
    glBindTextureUnit(4, 0);
    glBindTextureUnit(5, 0);
    glBindTextureUnit(6, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

static void light_gl_upload_buf(
        GLuint buf, size_t *cap, const void *data, size_t bytes)
{
    if (!engine_has_gl() || !bytes) return;
    render_orphan_reserve(buf, cap, bytes);
    glNamedBufferSubData(buf, 0, (GLsizeiptr) bytes, data);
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
    rl->locs.height.mode = glGetUniformLocation(ph, "u_mode");
    rl->locs.height.params = glGetUniformLocation(ph, "u_params");

    GLuint pm = shader_get(shader_light_mip)->id;
    rl->locs.mip.src_size = glGetUniformLocation(pm, "u_src_size");
    rl->locs.mip.dst_size = glGetUniformLocation(pm, "u_dst_size");

    GLuint pao = shader_get(shader_light_ao)->id;
    rl->locs.ao.light_vp = glGetUniformLocation(pao, "u_light_vp");
    rl->locs.ao.world_rect = glGetUniformLocation(pao, "u_world_rect");
    rl->locs.ao.pad_rect = glGetUniformLocation(pao, "u_pad_rect");
    rl->locs.ao.ao_params = glGetUniformLocation(pao, "u_ao_params");
    rl->locs.ao.wall_count = glGetUniformLocation(pao, "u_wall_count");
    rl->locs.ao.has_objs = glGetUniformLocation(pao, "u_has_objs");

    GLuint pa = shader_get(shader_light_accum)->id;
    rl->locs.accum.pass_mode = glGetUniformLocation(pa, "u_pass_mode");
    rl->locs.accum.light.base = glGetUniformLocation(pa, "u_light_base");
    rl->locs.accum.light.vp = glGetUniformLocation(pa, "u_light_vp");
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

    GLuint pd = shader_get(shader_light_denoise)->id;
    rl->locs.denoise.light_vp = glGetUniformLocation(pd, "u_light_vp");
    rl->locs.denoise.dir = glGetUniformLocation(pd, "u_dir");
    rl->locs.denoise.world_rect = glGetUniformLocation(pd, "u_world_rect");
    rl->locs.denoise.pad_rect = glGetUniformLocation(pd, "u_pad_rect");
    rl->locs.denoise.roof_rect = glGetUniformLocation(pd, "u_roof_rect");
    rl->locs.denoise.flags = glGetUniformLocation(pd, "u_flags");
    rl->locs.denoise.radius = glGetUniformLocation(pd, "u_radius");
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

    light_gl_clear_fbo(rl->height.fbo, 0.0f);
    light_gl_clear_fbo(rl->ao.fbo, 1.0f);
    light_gl_clear_fbo(rl->accum.fbo, 0.0f);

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
    glCreateBuffers(1, &rl->ssbo.walls.id);
    glCreateBuffers(1, &rl->ssbo.wall_idx.id);
    glCreateBuffers(1, &rl->ssbo.lights.id);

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

    light_gl_init_targets(rl);
}

static void light_gl_free(struct render_light *rl)
{
    light_gl_destroy_targets(rl);
    if (!engine_has_gl()) return;

    size_t buf_bytes = rl->ssbo.walls.cap + rl->ssbo.wall_idx.cap + rl->ssbo.lights.cap
        + rl->hgeom.vbo.cap + rl->hgeom.ebo.cap;
    if (buf_bytes) perf_vram_sub(engine_vram_gpu_buffers, buf_bytes);

    if (rl->ssbo.walls.id) glDeleteBuffers(1, &rl->ssbo.walls.id);
    if (rl->ssbo.wall_idx.id) glDeleteBuffers(1, &rl->ssbo.wall_idx.id);
    if (rl->ssbo.lights.id) glDeleteBuffers(1, &rl->ssbo.lights.id);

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
    light_gl_clear_fbo(rl->height.fbo, 0.0f);
}

static void light_gl_stamp_height(
        struct render_light *rl, GLuint tex, enum light_height_mode mode,
        float height, float opacity)
{
    if (!engine_has_gl() || !rl->h_mesh.verts.len || !rl->h_mesh.elems.len) return;

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->height.fbo);
    glViewport(0, 0, (GLsizei) rl->vp.height.w, (GLsizei) rl->vp.height.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glBlendFunc(GL_ONE, GL_ONE);

    light_gl_upload_buf(
            rl->hgeom.vbo.id, &rl->hgeom.vbo.cap,
            rl->h_mesh.verts.v, rl->h_mesh.verts.len * sizeof(rl->h_mesh.verts.v[0]));
    light_gl_upload_buf(
            rl->hgeom.ebo.id, &rl->hgeom.ebo.cap,
            rl->h_mesh.elems.v, rl->h_mesh.elems.len * sizeof(rl->h_mesh.elems.v[0]));

    glUseProgram(shader_get(shader_light_height)->id);
    glUniform4f(
            rl->locs.height.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);
    glUniform1i(rl->locs.height.mode, (GLint) mode);
    glUniform4f(
            rl->locs.height.params,
            height, opacity, rl->opts.alpha_cut, rl->opts.crisp_obj_alpha ? 1.0f : 0.0f);

    if (tex) glBindTextureUnit(0, tex);
    glBindVertexArray(rl->hgeom.vao);
    glDrawElements(GL_TRIANGLES, (GLsizei) rl->h_mesh.elems.len, GL_UNSIGNED_INT, nullptr);
    perf_count_render_draw(1U, 0U, (uint32_t) (rl->h_mesh.elems.len / 3U));
}

static void light_gl_build_mips(struct render_light *rl)
{
    if (!engine_has_gl() || rl->height.levels <= 1) return;

    engine_perf_scope(engine_perf_stage_light_heights, true);
    engine_perf_count_light_domain(engine_perf_light_mips);

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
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

static void light_gl_run_ao(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_ao, true);
    engine_perf_count_light_domain(engine_perf_light_ao);

    if (rl->opts.disable_contact_ao) {
        light_gl_clear_fbo(rl->ao.fbo, 1.0f);
        return;
    }

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->ao.fbo);
    glViewport(0, 0, (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h);

    glUseProgram(shader_get(shader_light_ao)->id);
    glUniform2f(rl->locs.ao.light_vp, (float) rl->vp.light.w, (float) rl->vp.light.h);
    glUniform4f(
            rl->locs.ao.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);
    glUniform4f(
            rl->locs.ao.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);
    glUniform2f(rl->locs.ao.ao_params, rl->env.ao.radius, rl->env.ao.strength);
    glUniform1ui(rl->locs.ao.wall_count, (uint32_t) rl->gpu.walls.len);
    glUniform1i(rl->locs.ao.has_objs, rl->cache.has_objs ? 1 : 0);

    glBindTextureUnit(0, rl->height.tex);
    if (rl->gpu.walls.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, rl->ssbo.walls.id);
    glBindVertexArray(rl->fs_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}

static bool light_gl_roof_rect(const struct render_light *rl, float out[4])
{
    const struct render_target *roof = rl->env.roof_mask;
    if (!roof) return false;
    struct render_proj ra = render_proj_is_nil(rl->env.roof_area)
        ? render_proj_rect(render_target_area(roof))
        : rl->env.roof_area;
    float rx = (float) (ra.x - rl->opts.world_area.x);
    float ry = (float) (ra.y - rl->opts.world_area.y);
    float rw = (float) ra.w;
    float rh = (float) ra.h;
    if (!f64_all_finite(rx, ry) || !f32_is_pos(rw) || !f32_is_pos(rh))
        return false;
    if (out) {
        out[0] = rx;
        out[1] = ry;
        out[2] = rw;
        out[3] = rh;
    }
    return true;
}

static uint32_t light_gl_accum_flags(const struct render_light *rl)
{
    uint32_t flags = 0;
    if (light_gl_roof_rect(rl, nullptr)) flags |= light_accum_flag_roof;
    if (rl->opts.disable_obj_shadows || !rl->cache.has_objs)
        flags |= light_accum_flag_no_objs;
    if (rl->opts.hard_wall_shadows)
        flags |= light_accum_flag_hard_wall;
    if (rl->opts.soft_obj_shadows && !rl->opts.disable_obj_shadows && rl->cache.has_objs)
        flags |= light_accum_flag_soft_objs;
    return flags;
}

static void light_gl_bind_accum_common(struct render_light *rl)
{
    glUseProgram(shader_get(shader_light_accum)->id);
    glBindVertexArray(rl->fs_vao);

    glUniform2f(rl->locs.accum.light.vp, (float) rl->vp.light.w, (float) rl->vp.light.h);
    glUniform4f(
            rl->locs.accum.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);
    glUniform4f(
            rl->locs.accum.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);

    uint32_t flags = light_gl_accum_flags(rl);
    float roof_rect[4] = {0};
    if (light_gl_roof_rect(rl, roof_rect)) {
        glUniform4f(
                rl->locs.accum.roof.rect,
                roof_rect[0], roof_rect[1], roof_rect[2], roof_rect[3]);
        glBindTextureUnit(5, render_target_tex(rl->env.roof_mask));
    }
    glUniform1f(rl->locs.accum.roof.h, rl->env.roof_height);

    glUniform1ui(rl->locs.accum.flags, flags);
    glUniform2i(
            rl->locs.accum.march_cfg,
            (GLint) rl->opts.max_march_steps, rl->height.levels - 1);

    float amb_out[4] = {0}, amb_in[4] = {0}, sun_col[4] = {0};
    rgba_to_linear_premul(rl->env.ambient.out.color, amb_out);
    rgba_to_linear_premul(rl->env.ambient.in.color, amb_in);
    rgba_to_linear_premul(rl->env.sun.color, sun_col);

    float ai_out = rl->env.ambient.out.intensity;
    float ai_in = rl->env.ambient.in.intensity;
    glUniform4f(
            rl->locs.accum.amb.out,
            amb_out[0] * ai_out, amb_out[1] * ai_out, amb_out[2] * ai_out, 1.0f);
    glUniform4f(
            rl->locs.accum.amb.in,
            amb_in[0] * ai_in, amb_in[1] * ai_in, amb_in[2] * ai_in, 1.0f);

    float si = rl->env.sun.intensity;
    float sun_indoor = 1.0f - rl->env.sun.indoor_atten;
    glUniform4f(
            rl->locs.accum.sun.col,
            sun_col[0] * si, sun_col[1] * si, sun_col[2] * si, sun_indoor);
    glUniform4f(
            rl->locs.accum.sun.dir,
            -cosf(rl->env.sun.azimuth), -sinf(rl->env.sun.azimuth),
            tanf(rl->env.sun.elevation), tanf(rl->env.sun.angular_radius));
    glUniform2ui(rl->locs.accum.sun.slice, rl->gpu.sun_walls.off, rl->gpu.sun_walls.cnt);

    glBindTextureUnit(0, rl->height.tex);
    glBindTextureUnit(4, rl->ao.tex);
    if (rl->gpu.walls.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, rl->ssbo.walls.id);
    if (rl->gpu.wall_idx.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, rl->ssbo.wall_idx.id);
    if (rl->gpu.lights.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, rl->ssbo.lights.id);
}

static void light_gl_draw_local_runs(
        struct render_light *rl, uint32_t base, uint32_t count)
{
    if (!count) return;
    assert((size_t) base + count <= rl->gpu.light_cookie_tex.len);

    uint32_t base_flags = light_gl_accum_flags(rl);
    uint32_t cur_flags = base_flags;
    GLuint bound_tex = 0;

    glUniform1i(rl->locs.accum.pass_mode, light_pass_local);

    uint32_t i = 0;
    while (i < count) {
        uint32_t tex = rl->gpu.light_cookie_tex.v[base + i];
        uint32_t run_len = 1;
        while (i + run_len < count && rl->gpu.light_cookie_tex.v[base + i + run_len] == tex)
            run_len++;

        uint32_t want_flags = tex ? (base_flags | light_accum_flag_cookie) : base_flags;
        if (want_flags != cur_flags) {
            glUniform1ui(rl->locs.accum.flags, want_flags);
            cur_flags = want_flags;
        }
        if (tex && tex != bound_tex) {
            glBindTextureUnit(6, (GLuint) tex);
            bound_tex = (GLuint) tex;
        }
        glUniform1ui(rl->locs.accum.light.base, base + i);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei) run_len);
        perf_count_render_draw(1U, run_len, run_len * 2U);
        i += run_len;
    }

    if (cur_flags != base_flags)
        glUniform1ui(rl->locs.accum.flags, base_flags);
}

static void light_gl_begin_accum(struct render_light *rl)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->accum.fbo);
    glViewport(0, 0, (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    light_gl_bind_accum_common(rl);
}

static void light_gl_enable_add_blend(void)
{
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
}

static void light_gl_run_static_ambient(struct render_light *rl)
{
    glDisable(GL_BLEND);
    glUniform1i(rl->locs.accum.pass_mode, light_pass_ambient);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}

static void light_gl_run_static_additive(struct render_light *rl)
{
    light_gl_enable_add_blend();

    if (rl->env.sun.on) {
        glUniform1i(rl->locs.accum.pass_mode, light_pass_sun);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        perf_count_render_draw(1U, 0U, 1U);
    }

    light_gl_draw_local_runs(rl, 0u, rl->gpu.static_cnt);
}

static void light_gl_run_static(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_accum, true);
    engine_perf_count_light_domain(engine_perf_light_static);

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    light_gl_begin_accum(rl);
    light_gl_run_static_ambient(rl);
    light_gl_run_static_additive(rl);
}

static void light_gl_copy_tex(
        struct render_light *rl, GLuint src_tex, GLuint dst_tex)
{
    if (!engine_has_gl()) return;
    glCopyImageSubData(
            src_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            dst_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h, 1);
}

static void light_gl_run_dyn(struct render_light *rl)
{
    if (!engine_has_gl() || !rl->gpu.dyn_cnt) return;

    engine_perf_scope(engine_perf_stage_light_accum, true);
    engine_perf_count_light_domain(engine_perf_light_dyn);

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    light_gl_begin_accum(rl);
    light_gl_enable_add_blend();
    light_gl_draw_local_runs(rl, rl->gpu.static_cnt, rl->gpu.dyn_cnt);
}

constexpr int32_t light_denoise_radius = 4;

static void light_gl_run_denoise(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_denoise, true);
    engine_perf_count_light_domain(engine_perf_light_denoise);
    light_gl_ensure_denoise(rl);

    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glUseProgram(shader_get(shader_light_denoise)->id);
    glBindVertexArray(rl->fs_vao);

    glUniform2f(rl->locs.denoise.light_vp, (float) rl->vp.light.w, (float) rl->vp.light.h);
    glUniform4f(
            rl->locs.denoise.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);
    glUniform4f(
            rl->locs.denoise.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);

    uint32_t flags = light_gl_accum_flags(rl) & (light_accum_flag_roof | light_accum_flag_no_objs);
    float roof_rect[4] = {0};
    if (light_gl_roof_rect(rl, roof_rect)) {
        glUniform4f(
                rl->locs.denoise.roof_rect,
                roof_rect[0], roof_rect[1], roof_rect[2], roof_rect[3]);
        glBindTextureUnit(2, render_target_tex(rl->env.roof_mask));
    }

    if ((flags & light_accum_flag_no_objs) == 0u)
        glBindTextureUnit(1, rl->height.tex);
    glUniform1ui(rl->locs.denoise.flags, flags);
    glUniform1i(rl->locs.denoise.radius, light_denoise_radius);

    // Separable H pass: raw accum -> denoise.scratch (accum stays pristine).
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.scratch.fbo);
    glViewport(0, 0, (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h);
    glBindTextureUnit(0, rl->accum.tex);
    glUniform2f(rl->locs.denoise.dir, 1.0f, 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);

    // Separable V pass: denoise.scratch -> denoise.out.
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.out.fbo);
    glBindTextureUnit(0, rl->denoise.scratch.tex);
    glUniform2f(rl->locs.denoise.dir, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}
