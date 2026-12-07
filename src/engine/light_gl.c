/* light_gl.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// OpenGL 4.5 DSA resource management and pass execution for 2D HDR lighting,
// max-height mip pyramid, cached R8 contact AO, and RGBA16F lightmap caching.
// See algos/lighting.html (Sections 4, 5, 6.2.1, 6.4).


// -----------------------------------------------------------------------------
// gpu layouts & state
// -----------------------------------------------------------------------------

constexpr uint32_t light_wall_flag_inf = 1u;

constexpr uint32_t light_accum_flag_roof      = 1u;
constexpr uint32_t light_accum_flag_no_objs   = 2u;
constexpr uint32_t light_accum_flag_hard_wall = 4u;

constexpr int32_t light_pass_ambient = 0;
constexpr int32_t light_pass_sun     = 1;
constexpr int32_t light_pass_local   = 2;

struct gpu_wall
{
    float ab[4];
    float h_op_bleed[4];
    float tint[4];
};
static_assert(sizeof(struct gpu_wall) == 48);

struct gpu_light
{
    float pos_z_rs[4];
    float rad_core_k[4];
    float dir_spread_soft[4];
    float col_center[4];
    float col_edge[4];
    uint32_t wall_slice[4];
};
static_assert(sizeof(struct gpu_light) == 96);

struct light_height_vert
{
    float pos[2];
    float uv[2];
};
static_assert(sizeof(struct light_height_vert) == 16);

struct light_gl_saved
{
    GLint draw_fbo;
    GLint vp[4];
    bool scissor;
};

struct render_light
{
    struct render_light_opts opts;
    struct render_light_env env;
    struct dim light_vp;
    struct dim height_vp;
    struct
    {
        double x, y, w, h;
    } pad_rect;

    struct
    {
        bool walls;
        bool mips;
        bool ao;
        bool static_pass;
        bool final_pass;
    } dirty;

    struct
    {
        bool static_valid;
        bool lightmap_is_static;
        bool has_objs;
    } cache;

    arr(struct render_light_wall) walls;
    arr(struct render_light_src) statics;
    arr(struct render_light_src) dyns;

    arr(struct gpu_wall) gpu_walls;
    arr(uint32_t) gpu_wall_idx;
    arr(struct gpu_light) gpu_lights;
    uint32_t sun_wall_off;
    uint32_t sun_wall_cnt;

    arr(struct light_height_vert) h_verts;
    arr(uint32_t) h_elems;
    struct mesh scratch;

    struct
    {
        GLuint tex, fbo, mip_fbo;
        GLsizei levels;
    } height;

    struct { GLuint tex, fbo; } ao;
    struct { GLuint tex, fbo; } accum;
    struct { GLuint tex, fbo; } static_lm;

    struct
    {
        GLuint walls, wall_idx, lights;
        size_t walls_cap, wall_idx_cap, lights_cap;
    } ssbo;

    struct
    {
        GLuint vao, vbo, ebo;
        size_t vbo_cap, ebo_cap;
    } hgeom;

    GLuint fs_vao;

    struct
    {
        struct { GLint pad_rect, mode, params; } height;
        struct { GLint src_tex, src_level, src_size, dst_size; } mip;
        struct { GLint light_vp, world_rect, pad_rect, ao_params, wall_count, has_objs; } ao;
        struct
        {
            GLint pass_mode, light_base, light_vp, world_rect, pad_rect, roof_rect;
            GLint amb_out, amb_in, sun_col, sun_dir, sun_slice, flags, march_cfg;
        } accum;
    } locs;
};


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

static void light_gl_restore(struct light_gl_saved st)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) st.draw_fbo);
    glViewport(st.vp[0], st.vp[1], st.vp[2], st.vp[3]);
    if (st.scissor) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_FRAMEBUFFER_SRGB);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(4, 0);
    glBindTextureUnit(5, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

static void light_gl_upload_buf(
        GLuint buf, size_t *cap, const void *data, size_t bytes)
{
    if (!bytes) return;
    if (bytes > *cap) {
        size_t next = locus_max(*cap ? *cap * 2 : (size_t) 4096, bytes);
        glNamedBufferData(buf, (GLsizeiptr) next, nullptr, GL_STREAM_DRAW);
        *cap = next;
    }
    else {
        glNamedBufferData(buf, (GLsizeiptr) *cap, nullptr, GL_STREAM_DRAW);
    }
    glNamedBufferSubData(buf, 0, (GLsizeiptr) bytes, data);
}

static GLuint light_gl_make_tex(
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

static GLuint light_gl_make_fbo(GLuint tex, GLint level, const char *tag)
{
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, level);
    GLenum status = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        failf("[gl:light:%s] incomplete framebuffer (0x%x)", tag, status);
    return fbo;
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
    rl->locs.mip.src_tex = glGetUniformLocation(pm, "u_src_tex");
    rl->locs.mip.src_level = glGetUniformLocation(pm, "u_src_level");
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
    rl->locs.accum.light_base = glGetUniformLocation(pa, "u_light_base");
    rl->locs.accum.light_vp = glGetUniformLocation(pa, "u_light_vp");
    rl->locs.accum.world_rect = glGetUniformLocation(pa, "u_world_rect");
    rl->locs.accum.pad_rect = glGetUniformLocation(pa, "u_pad_rect");
    rl->locs.accum.roof_rect = glGetUniformLocation(pa, "u_roof_rect");
    rl->locs.accum.amb_out = glGetUniformLocation(pa, "u_amb_out");
    rl->locs.accum.amb_in = glGetUniformLocation(pa, "u_amb_in");
    rl->locs.accum.sun_col = glGetUniformLocation(pa, "u_sun_col");
    rl->locs.accum.sun_dir = glGetUniformLocation(pa, "u_sun_dir");
    rl->locs.accum.sun_slice = glGetUniformLocation(pa, "u_sun_slice");
    rl->locs.accum.flags = glGetUniformLocation(pa, "u_flags");
    rl->locs.accum.march_cfg = glGetUniformLocation(pa, "u_march_cfg");
}

static void light_gl_destroy_targets(struct render_light *rl)
{
    if (!engine_has_gl()) return;

    if (rl->height.fbo) glDeleteFramebuffers(1, &rl->height.fbo);
    if (rl->height.mip_fbo) glDeleteFramebuffers(1, &rl->height.mip_fbo);
    if (rl->height.tex) glDeleteTextures(1, &rl->height.tex);

    if (rl->ao.fbo) glDeleteFramebuffers(1, &rl->ao.fbo);
    if (rl->ao.tex) glDeleteTextures(1, &rl->ao.tex);

    if (rl->accum.fbo) glDeleteFramebuffers(1, &rl->accum.fbo);
    if (rl->accum.tex) glDeleteTextures(1, &rl->accum.tex);

    if (rl->static_lm.fbo) glDeleteFramebuffers(1, &rl->static_lm.fbo);
    if (rl->static_lm.tex) glDeleteTextures(1, &rl->static_lm.tex);

    rl->height = (typeof(rl->height)) {0};
    rl->ao = (typeof(rl->ao)) {0};
    rl->accum = (typeof(rl->accum)) {0};
    rl->static_lm = (typeof(rl->static_lm)) {0};
}

static void light_gl_compute_dims(struct render_light *rl)
{
    unit lw = locus_max((unit) 1, (unit) lround((double) rl->opts.viewport.w * rl->opts.scale));
    unit lh = locus_max((unit) 1, (unit) lround((double) rl->opts.viewport.h * rl->opts.scale));
    rl->light_vp = make_dim(lw, lh);

    double px_per_x = (double) lw / (double) rl->opts.world_area.w;
    double px_per_y = (double) lh / (double) rl->opts.world_area.h;

    // Align overscan border to exact height-buffer texel boundaries around world_area.
    unit pad_px_x = (unit) ceil((double) rl->opts.overscan * px_per_x);
    unit pad_px_y = (unit) ceil((double) rl->opts.overscan * px_per_y);
    double pad_wx = (double) pad_px_x / px_per_x;
    double pad_wy = (double) pad_px_y / px_per_y;

    rl->height_vp = make_dim(lw + 2 * pad_px_x, lh + 2 * pad_px_y);
    rl->pad_rect.x = -pad_wx;
    rl->pad_rect.y = -pad_wy;
    rl->pad_rect.w = (double) rl->opts.world_area.w + 2.0 * pad_wx;
    rl->pad_rect.h = (double) rl->opts.world_area.h + 2.0 * pad_wy;
}

static void light_gl_init_targets(struct render_light *rl)
{
    assert(engine_has_gl());
    light_gl_compute_dims(rl);

    GLsizei hw = (GLsizei) rl->height_vp.w;
    GLsizei hh = (GLsizei) rl->height_vp.h;
    GLsizei levels = (GLsizei) stdc_bit_width((uint64_t) locus_max(hw, hh));
    rl->height.levels = locus_max(levels, 1);
    rl->height.tex = light_gl_make_tex(
            GL_RG16F, hw, hh, rl->height.levels, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    rl->height.fbo = light_gl_make_fbo(rl->height.tex, 0, "height");
    glCreateFramebuffers(1, &rl->height.mip_fbo);

    GLsizei lw = (GLsizei) rl->light_vp.w;
    GLsizei lh = (GLsizei) rl->light_vp.h;
    rl->ao.tex = light_gl_make_tex(GL_R8, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->ao.fbo = light_gl_make_fbo(rl->ao.tex, 0, "ao");

    rl->accum.tex = light_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->accum.fbo = light_gl_make_fbo(rl->accum.tex, 0, "accum");

    float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    if (scissor) glDisable(GL_SCISSOR_TEST);
    glClearNamedFramebufferfv(rl->height.fbo, GL_COLOR, 0, zero);
    glClearNamedFramebufferfv(rl->ao.fbo, GL_COLOR, 0, one);
    glClearNamedFramebufferfv(rl->accum.fbo, GL_COLOR, 0, zero);
    if (scissor) glEnable(GL_SCISSOR_TEST);
}

static void light_gl_ensure_static_lm(struct render_light *rl)
{
    if (rl->static_lm.tex) return;
    GLsizei lw = (GLsizei) rl->light_vp.w;
    GLsizei lh = (GLsizei) rl->light_vp.h;
    rl->static_lm.tex = light_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->static_lm.fbo = light_gl_make_fbo(rl->static_lm.tex, 0, "static");
}

static void light_gl_init(struct render_light *rl)
{
    assert(engine_has_gl());

    light_gl_query_locs(rl);
    glCreateBuffers(1, &rl->ssbo.walls);
    glCreateBuffers(1, &rl->ssbo.wall_idx);
    glCreateBuffers(1, &rl->ssbo.lights);

    glCreateVertexArrays(1, &rl->fs_vao);
    glCreateVertexArrays(1, &rl->hgeom.vao);
    glCreateBuffers(1, &rl->hgeom.vbo);
    glCreateBuffers(1, &rl->hgeom.ebo);

    glVertexArrayVertexBuffer(
            rl->hgeom.vao, 0, rl->hgeom.vbo, 0, sizeof(struct light_height_vert));
    glVertexArrayElementBuffer(rl->hgeom.vao, rl->hgeom.ebo);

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

    if (rl->ssbo.walls) glDeleteBuffers(1, &rl->ssbo.walls);
    if (rl->ssbo.wall_idx) glDeleteBuffers(1, &rl->ssbo.wall_idx);
    if (rl->ssbo.lights) glDeleteBuffers(1, &rl->ssbo.lights);

    if (rl->hgeom.vao) glDeleteVertexArrays(1, &rl->hgeom.vao);
    if (rl->hgeom.vbo) glDeleteBuffers(1, &rl->hgeom.vbo);
    if (rl->hgeom.ebo) glDeleteBuffers(1, &rl->hgeom.ebo);
    if (rl->fs_vao) glDeleteVertexArrays(1, &rl->fs_vao);
}


// -----------------------------------------------------------------------------
// pass execution
// -----------------------------------------------------------------------------

static void light_gl_clear_height(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    if (scissor) glDisable(GL_SCISSOR_TEST);
    float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glClearNamedFramebufferfv(rl->height.fbo, GL_COLOR, 0, zero);
    if (scissor) glEnable(GL_SCISSOR_TEST);
}

static void light_gl_stamp_height(
        struct render_light *rl, GLuint tex, int mode, float height, float opacity)
{
    if (!rl->h_verts.len || !rl->h_elems.len) return;

    struct light_gl_saved saved = light_gl_save();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->height.fbo);
    glViewport(0, 0, (GLsizei) rl->height_vp.w, (GLsizei) rl->height_vp.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glBlendFunc(GL_ONE, GL_ONE);

    light_gl_upload_buf(
            rl->hgeom.vbo, &rl->hgeom.vbo_cap,
            rl->h_verts.v, rl->h_verts.len * sizeof(rl->h_verts.v[0]));
    light_gl_upload_buf(
            rl->hgeom.ebo, &rl->hgeom.ebo_cap,
            rl->h_elems.v, rl->h_elems.len * sizeof(rl->h_elems.v[0]));

    glUseProgram(shader_get(shader_light_height)->id);
    glUniform4f(
            rl->locs.height.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);
    glUniform1i(rl->locs.height.mode, mode);
    glUniform4f(rl->locs.height.params, height, opacity, rl->opts.alpha_cut, 0.0f);

    if (tex) glBindTextureUnit(0, tex);
    glBindVertexArray(rl->hgeom.vao);
    glDrawElements(GL_TRIANGLES, (GLsizei) rl->h_elems.len, GL_UNSIGNED_INT, nullptr);

    light_gl_restore(saved);
}

static void light_gl_build_mips(struct render_light *rl)
{
    if (rl->height.levels <= 1) return;

    struct light_gl_saved saved = light_gl_save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glUseProgram(shader_get(shader_light_mip)->id);
    glBindVertexArray(rl->fs_vao);
    glBindTextureUnit(0, rl->height.tex);
    glUniform1i(rl->locs.mip.src_tex, 0);

    GLsizei sw = (GLsizei) rl->height_vp.w;
    GLsizei sh = (GLsizei) rl->height_vp.h;
    for (GLsizei lvl = 1; lvl < rl->height.levels; ++lvl) {
        GLsizei dw = locus_max(sw >> 1, 1);
        GLsizei dh = locus_max(sh >> 1, 1);

        // Restrict texture sampling strictly to lvl - 1 to avoid FBO feedback loops.
        glTextureParameteri(rl->height.tex, GL_TEXTURE_BASE_LEVEL, lvl - 1);
        glTextureParameteri(rl->height.tex, GL_TEXTURE_MAX_LEVEL, lvl - 1);
        glNamedFramebufferTexture(rl->height.mip_fbo, GL_COLOR_ATTACHMENT0, rl->height.tex, lvl);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->height.mip_fbo);
        glViewport(0, 0, dw, dh);
        glUniform1i(rl->locs.mip.src_level, 0);
        glUniform2i(rl->locs.mip.src_size, sw, sh);
        glUniform2i(rl->locs.mip.dst_size, dw, dh);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        sw = dw;
        sh = dh;
    }

    glTextureParameteri(rl->height.tex, GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(rl->height.tex, GL_TEXTURE_MAX_LEVEL, rl->height.levels - 1);
    light_gl_restore(saved);
}

static void light_gl_run_ao(struct render_light *rl)
{
    struct light_gl_saved saved = light_gl_save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    if (rl->opts.disable_contact_ao) {
        float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glClearNamedFramebufferfv(rl->ao.fbo, GL_COLOR, 0, one);
        light_gl_restore(saved);
        return;
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->ao.fbo);
    glViewport(0, 0, (GLsizei) rl->light_vp.w, (GLsizei) rl->light_vp.h);

    glUseProgram(shader_get(shader_light_ao)->id);
    glUniform2f(rl->locs.ao.light_vp, (float) rl->light_vp.w, (float) rl->light_vp.h);
    glUniform4f(
            rl->locs.ao.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);
    glUniform4f(
            rl->locs.ao.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);
    glUniform2f(rl->locs.ao.ao_params, rl->env.ao_radius, rl->env.ao_strength);
    glUniform1ui(rl->locs.ao.wall_count, (uint32_t) rl->gpu_walls.len);
    glUniform1i(rl->locs.ao.has_objs, rl->cache.has_objs ? 1 : 0);

    glBindTextureUnit(0, rl->height.tex);
    if (rl->gpu_walls.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, rl->ssbo.walls);
    glBindVertexArray(rl->fs_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    light_gl_restore(saved);
}

static void light_gl_bind_accum_common(struct render_light *rl)
{
    glUseProgram(shader_get(shader_light_accum)->id);
    glBindVertexArray(rl->fs_vao);

    glUniform2f(rl->locs.accum.light_vp, (float) rl->light_vp.w, (float) rl->light_vp.h);
    glUniform4f(
            rl->locs.accum.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);
    glUniform4f(
            rl->locs.accum.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);

    const struct render_target *roof = rl->env.roof_mask;
    uint32_t flags = 0;
    if (roof) {
        flags |= light_accum_flag_roof;
        struct rect ra = render_target_area(roof);
        glUniform4f(
                rl->locs.accum.roof_rect,
                (float) ((double) ra.x - (double) rl->opts.world_area.x),
                (float) ((double) ra.y - (double) rl->opts.world_area.y),
                (float) ra.w, (float) ra.h);
        glBindTextureUnit(5, render_target_tex(roof));
    }
    if (rl->opts.disable_obj_shadows || !rl->cache.has_objs)
        flags |= light_accum_flag_no_objs;
    if (rl->opts.hard_wall_shadows)
        flags |= light_accum_flag_hard_wall;

    glUniform1ui(rl->locs.accum.flags, flags);
    glUniform2i(
            rl->locs.accum.march_cfg,
            (GLint) rl->opts.max_march_steps, rl->height.levels - 1);

    float amb_out[4] = {0}, amb_in[4] = {0}, sun_col[4] = {0};
    rgba_to_linear_premul(rl->env.ambient_out, amb_out);
    rgba_to_linear_premul(rl->env.ambient_in, amb_in);
    rgba_to_linear_premul(rl->env.sun_color, sun_col);

    float ai = rl->env.ambient_intensity;
    glUniform4f(rl->locs.accum.amb_out, amb_out[0] * ai, amb_out[1] * ai, amb_out[2] * ai, 1.0f);
    glUniform4f(rl->locs.accum.amb_in, amb_in[0] * ai, amb_in[1] * ai, amb_in[2] * ai, 1.0f);

    float si = rl->env.sun_intensity;
    glUniform4f(rl->locs.accum.sun_col, sun_col[0] * si, sun_col[1] * si, sun_col[2] * si, 1.0f);
    glUniform4f(
            rl->locs.accum.sun_dir,
            -cosf(rl->env.sun_azimuth), -sinf(rl->env.sun_azimuth),
            tanf(rl->env.sun_elevation), tanf(rl->env.sun_angular_radius));
    glUniform2ui(rl->locs.accum.sun_slice, rl->sun_wall_off, rl->sun_wall_cnt);

    glBindTextureUnit(0, rl->height.tex);
    glBindTextureUnit(4, rl->ao.tex);
    if (rl->gpu_walls.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, rl->ssbo.walls);
    if (rl->gpu_wall_idx.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, rl->ssbo.wall_idx);
    if (rl->gpu_lights.len) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, rl->ssbo.lights);
}

static void light_gl_run_static(struct render_light *rl)
{
    struct light_gl_saved saved = light_gl_save();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->accum.fbo);
    glViewport(0, 0, (GLsizei) rl->light_vp.w, (GLsizei) rl->light_vp.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);

    light_gl_bind_accum_common(rl);

    // 1. Seed ambient * cached_AO (overwrite).
    glDisable(GL_BLEND);
    glUniform1i(rl->locs.accum.pass_mode, light_pass_ambient);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 2. Additive sun + static lights.
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);

    if (rl->env.has_sun) {
        glUniform1i(rl->locs.accum.pass_mode, light_pass_sun);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    if (rl->statics.len) {
        glUniform1i(rl->locs.accum.pass_mode, light_pass_local);
        glUniform1ui(rl->locs.accum.light_base, 0u);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei) rl->statics.len);
    }

    light_gl_restore(saved);
}

static void light_gl_copy_tex(
        struct render_light *rl, GLuint src_tex, GLuint dst_tex)
{
    glCopyImageSubData(
            src_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            dst_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            (GLsizei) rl->light_vp.w, (GLsizei) rl->light_vp.h, 1);
}

static void light_gl_run_dyn(struct render_light *rl)
{
    if (!rl->dyns.len) return;

    struct light_gl_saved saved = light_gl_save();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->accum.fbo);
    glViewport(0, 0, (GLsizei) rl->light_vp.w, (GLsizei) rl->light_vp.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);

    light_gl_bind_accum_common(rl);
    glUniform1i(rl->locs.accum.pass_mode, light_pass_local);
    glUniform1ui(rl->locs.accum.light_base, (uint32_t) rl->statics.len);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei) rl->dyns.len);

    light_gl_restore(saved);
}
