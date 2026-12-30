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

static bool light_gl_denoise_dyn_box(const struct render_light *rl, int32_t out_px[4])
{
    if (!rl->gpu.dyn_cnt) return false;
    double ww = rl->opts.world_area.w;
    double wh = rl->opts.world_area.h;
    int32_t lw = (int32_t) rl->vp.light.w;
    int32_t lh = (int32_t) rl->vp.light.h;
    double sx = (double) lw / ww;
    double sy = (double) lh / wh;

    int32_t x0 = lw, y0 = lh, x1 = 0, y1 = 0;
    for (uint32_t i = 0; i < rl->gpu.dyn_cnt; ++i) {
        const struct gpu_light *l = &rl->gpu.lights.v[rl->gpu.static_cnt + i];
        double lx = (double) l->pos_z_rs[0];
        double ly = (double) l->pos_z_rs[1];
        double r = (double) l->rad_core_k[0];
        double wx0 = fmax(lx - r, 0.0), wx1 = fmin(lx + r, ww);
        double wy0 = fmax(ly - r, 0.0), wy1 = fmin(ly + r, wh);
        if (wx0 >= wx1 || wy0 >= wy1) continue;

        x0 = locus_min(x0, (int32_t) floor(wx0 * sx));
        x1 = locus_max(x1, (int32_t) ceil(wx1 * sx));
        y0 = locus_min(y0, (int32_t) floor((wh - wy1) * sy));
        y1 = locus_max(y1, (int32_t) ceil((wh - wy0) * sy));
    }

    x0 = locus_bound(x0, 0, lw);
    x1 = locus_bound(x1, 0, lw);
    y0 = locus_bound(y0, 0, lh);
    y1 = locus_bound(y1, 0, lh);
    if (x0 >= x1 || y0 >= y1) return false;

    out_px[0] = x0;
    out_px[1] = y0;
    out_px[2] = x1;
    out_px[3] = y1;
    return true;
}

static void light_gl_denoise_pad_scissor(
        const struct render_light *rl, const int32_t box[4], int32_t pad, int32_t out_sc[4])
{
    int32_t lw = (int32_t) rl->vp.light.w;
    int32_t lh = (int32_t) rl->vp.light.h;
    int32_t x0 = locus_bound(box[0] - pad, 0, lw);
    int32_t y0 = locus_bound(box[1] - pad, 0, lh);
    int32_t x1 = locus_bound(box[2] + pad, 0, lw);
    int32_t y1 = locus_bound(box[3] + pad, 0, lh);
    out_sc[0] = x0;
    out_sc[1] = y0;
    out_sc[2] = locus_max(x1 - x0, 0);
    out_sc[3] = locus_max(y1 - y0, 0);
}

static void light_gl_denoise_bind(struct render_light *rl)
{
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

static void light_gl_denoise_two_pass(
        struct render_light *rl, GLuint src_tex, const int32_t *opt_h_sc, const int32_t *opt_v_sc)
{
    if (opt_h_sc) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(opt_h_sc[0], opt_h_sc[1], opt_h_sc[2], opt_h_sc[3]);
    }
    else {
        glDisable(GL_SCISSOR_TEST);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.scratch.fbo);
    glBindTextureUnit(0, src_tex);
    glUniform2f(rl->locs.denoise.dir, 1.0f, 0.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);

    if (opt_v_sc) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(opt_v_sc[0], opt_v_sc[1], opt_v_sc[2], opt_v_sc[3]);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->denoise.out.fbo);
    glBindTextureUnit(0, rl->denoise.scratch.tex);
    glUniform2f(rl->locs.denoise.dir, 0.0f, 1.0f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);

    if (opt_h_sc || opt_v_sc) glDisable(GL_SCISSOR_TEST);
}

static void light_gl_run_denoise_exec(struct render_light *rl, bool static_ran)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_denoise, true);
    engine_perf_count_light_domain(engine_perf_light_denoise);
    light_gl_ensure_denoise(rl);

    if (static_ran) {
        rl->denoise.base.valid = false;
        rl->denoise.has_prev_dyn = false;
    }

    if (!rl->gpu.dyn_cnt && rl->denoise.base.valid) {
        if (rl->denoise.has_prev_dyn) {
            const int32_t *pb = rl->denoise.prev_box;
            glCopyImageSubData(
                    rl->denoise.base.tex, GL_TEXTURE_2D, 0, pb[0], pb[1], 0,
                    rl->denoise.out.tex, GL_TEXTURE_2D, 0, pb[0], pb[1], 0,
                    pb[2], pb[3], 1);
            rl->denoise.has_prev_dyn = false;
        }
        return;
    }

    light_gl_denoise_bind(rl);

    if (!rl->denoise.base.valid) {
        if (!rl->gpu.dyn_cnt) {
            light_gl_denoise_two_pass(rl, rl->accum.tex, nullptr, nullptr);
            light_gl_copy_tex(rl, rl->denoise.out.tex, rl->denoise.base.tex);
            rl->denoise.base.valid = true;
            rl->denoise.has_prev_dyn = false;
            return;
        }
        if (rl->cache.static_valid && rl->static_lm.tex) {
            light_gl_denoise_two_pass(rl, rl->static_lm.tex, nullptr, nullptr);
            light_gl_copy_tex(rl, rl->denoise.out.tex, rl->denoise.base.tex);
            rl->denoise.base.valid = true;
            rl->denoise.has_prev_dyn = false;
        }
        else {
            light_gl_denoise_two_pass(rl, rl->accum.tex, nullptr, nullptr);
            return;
        }
    }

    if (rl->denoise.has_prev_dyn) {
        const int32_t *pb = rl->denoise.prev_box;
        glCopyImageSubData(
                rl->denoise.base.tex, GL_TEXTURE_2D, 0, pb[0], pb[1], 0,
                rl->denoise.out.tex, GL_TEXTURE_2D, 0, pb[0], pb[1], 0,
                pb[2], pb[3], 1);
        rl->denoise.has_prev_dyn = false;
    }

    int32_t dyn_box[4] = {0};
    if (!light_gl_denoise_dyn_box(rl, dyn_box)) return;

    int32_t h_sc[4] = {0}, v_sc[4] = {0};
    light_gl_denoise_pad_scissor(rl, dyn_box, 2 * light_denoise_radius, h_sc);
    light_gl_denoise_pad_scissor(rl, dyn_box, light_denoise_radius, v_sc);
    if (v_sc[2] <= 0 || v_sc[3] <= 0) return;

    light_gl_denoise_two_pass(rl, rl->accum.tex, h_sc, v_sc);
    memcpy(rl->denoise.prev_box, v_sc, sizeof(v_sc));
    rl->denoise.has_prev_dyn = true;
}
