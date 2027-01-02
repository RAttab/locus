/* light_gl_passes.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// OpenGL 4.5 DSA pass execution for R8 contact AO, RGBA16F static/dynamic
// light accumulation, and scissored bilateral denoising. See algos/lighting.html.


// -----------------------------------------------------------------------------
// pass 2: contact ao
// -----------------------------------------------------------------------------

static void light_gl_run_ao_exec(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_ao, true);
    engine_perf_count_light_domain(engine_perf_light_ao);

    if (rl->opts.disable_contact_ao) {
        light_gl_clear_fbo(rl->ao.fbo, 1.0f);
        return;
    }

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
    glUniform2f(rl->locs.ao.params, rl->env.ao.radius, rl->env.ao.strength);
    glUniform1ui(rl->locs.ao.wall_count, rl->gpu.ao.wall_cnt);
    glUniform1ui(rl->locs.ao.grid_base, rl->gpu.ao.grid_base);
    glUniform1i(rl->locs.ao.has_objs, rl->cache.has_objs ? 1 : 0);
    glUniform1i(rl->locs.ao.fast_ao, rl->opts.fast_ao ? 1 : 0);
    glUniform2f(
            rl->locs.ao.noise_offset,
            rl->opts.noise_offset.x, rl->opts.noise_offset.y);

    glBindTextureUnit(0, rl->height.tex);
    if (rl->gpu.ao.wall_cnt) {
        light_gl_bind_ssbo(1, &rl->ssbo.walls);
        light_gl_bind_ssbo(2, &rl->ssbo.wall_idx);
    }
    glBindVertexArray(rl->fs_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}


// -----------------------------------------------------------------------------
// pass 3: light accumulation
// -----------------------------------------------------------------------------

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
    glUniform2i(rl->locs.accum.height_vp, (GLint) rl->vp.height.w, (GLint) rl->vp.height.h);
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
        glBindTextureUnit(7, rl->roof_mip.tex);
        glUniform2i(
                rl->locs.accum.roof.vp,
                (GLint) rl->roof_mip.vp.w, (GLint) rl->roof_mip.vp.h);
        glUniform1i(rl->locs.accum.roof.max_mip, locus_max(rl->roof_mip.levels - 1, 0));
    }
    glUniform1f(rl->locs.accum.roof.h, rl->env.roof_height);

    glUniform1ui(rl->locs.accum.flags, flags);
    glUniform4i(
            rl->locs.accum.march_cfg,
            (GLint) rl->opts.max_march_steps,
            rl->height.levels - 1,
            (GLint) rl->opts.roof_sun_taps,
            (GLint) rl->opts.max_transit_steps);
    glUniform2f(
            rl->locs.accum.noise_offset,
            rl->opts.noise_offset.x, rl->opts.noise_offset.y);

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
    light_gl_bind_ssbo(1, &rl->ssbo.walls);
    light_gl_bind_ssbo(2, &rl->ssbo.wall_idx);
    light_gl_bind_ssbo(3, &rl->ssbo.lights);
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

static void light_gl_run_static_exec(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_accum, true);
    engine_perf_count_light_domain(engine_perf_light_static);

    light_gl_begin_accum(rl);
    glDisable(GL_BLEND);
    glUniform1i(rl->locs.accum.pass_mode, light_pass_ambient);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);

    light_gl_enable_add_blend();
    if (rl->env.sun.on) {
        glUniform1i(rl->locs.accum.pass_mode, light_pass_sun);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        perf_count_render_draw(1U, 0U, 1U);
    }
    light_gl_draw_local_runs(rl, 0u, rl->gpu.static_cnt);
}

static void light_gl_copy_tex(
        struct render_light *rl, GLuint src_tex, GLuint dst_tex)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_accum, true);
    glCopyImageSubData(
            src_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            dst_tex, GL_TEXTURE_2D, 0, 0, 0, 0,
            (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h, 1);
}

static void light_gl_run_dyn_exec(struct render_light *rl)
{
    if (!engine_has_gl() || !rl->gpu.dyn_cnt) return;

    engine_perf_scope(engine_perf_stage_light_accum, true);
    engine_perf_count_light_domain(engine_perf_light_dyn);

    light_gl_begin_accum(rl);
    light_gl_enable_add_blend();
    light_gl_draw_local_runs(rl, rl->gpu.static_cnt, rl->gpu.dyn_cnt);
}


// -----------------------------------------------------------------------------
// pass 3b: bilateral shadow denoise
// -----------------------------------------------------------------------------

constexpr int32_t light_denoise_radius = 4;

static void light_gl_denoise_bind(struct render_light *rl)
{
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glUseProgram(shader_get(shader_light_denoise)->id);
    glBindVertexArray(rl->fs_vao);

    glUniform2f(rl->locs.denoise.light_vp, (float) rl->vp.light.w, (float) rl->vp.light.h);
    glUniform4f(
            rl->locs.denoise.world_rect, 0.0f, 0.0f,
            (float) rl->opts.world_area.w, (float) rl->opts.world_area.h);

    uint32_t flags = light_gl_accum_flags(rl) & (light_accum_flag_roof | light_accum_flag_no_objs);
    float roof_rect[4] = {0};
    if (light_gl_roof_rect(rl, roof_rect)) {
        glUniform4f(
                rl->locs.denoise.roof.rect,
                roof_rect[0], roof_rect[1], roof_rect[2], roof_rect[3]);
        glBindTextureUnit(2, render_target_tex(rl->env.roof_mask));
        glBindTextureUnit(3, rl->roof_mip.tex);
        glUniform2i(
                rl->locs.denoise.roof.vp,
                (GLint) rl->roof_mip.vp.w, (GLint) rl->roof_mip.vp.h);
    }

    if ((flags & light_accum_flag_no_objs) == 0u)
        glBindTextureUnit(1, rl->height.tex);

    float sigma_s = fmaxf((float) light_denoise_radius * 0.55f, 1.0f);
    float inv_2s2 = -0.5f / (sigma_s * sigma_s);
    glUniform4f(
            rl->locs.denoise.spatial_w,
            expf(1.0f * inv_2s2), expf(4.0f * inv_2s2),
            expf(9.0f * inv_2s2), expf(16.0f * inv_2s2));

    GLint pad_x = (GLint) ((rl->vp.height.w - rl->vp.light.w) / 2);
    GLint pad_y = (GLint) ((rl->vp.height.h - rl->vp.light.h) / 2);
    glUniform2i(rl->locs.denoise.pad_off, pad_x, pad_y);
    glUniform2i(rl->locs.denoise.height_vp, (GLint) rl->vp.height.w, (GLint) rl->vp.height.h);
    glUniform2i(
            rl->locs.denoise.mip_cfg,
            locus_max(rl->height.levels - 1, 0),
            locus_max(rl->roof_mip.levels - 1, 0));
    glUniform1ui(rl->locs.denoise.flags, flags);
    glUniform1i(rl->locs.denoise.radius, light_denoise_radius);
    glViewport(0, 0, (GLsizei) rl->vp.light.w, (GLsizei) rl->vp.light.h);
}

static void light_gl_run_denoise_exec(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_denoise, true);
    engine_perf_count_light_domain(engine_perf_light_denoise);
    light_gl_ensure_denoise(rl);
    light_gl_denoise_bind(rl);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.scratch.fbo);
    glBindTextureUnit(0, rl->accum.tex);
    glUniform2f(rl->locs.denoise.dir, 1.0f, 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.out.fbo);
    glBindTextureUnit(0, rl->denoise.scratch.tex);
    glUniform2f(rl->locs.denoise.dir, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}
