/* render_target.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// target
// -----------------------------------------------------------------------------

struct render_target
{
    uint64_t id, gen;
    struct dim viewport;
    struct rect area;
    struct engine_scale scale;
    enum render_target_fmt fmt;
    uint8_t samples;
    bool stencil;
    struct { size_t bytes; enum engine_vram_cat cat; } vram;

    struct
    {
        GLuint fbo;
        GLuint color_rbo;
        GLuint stencil_rbo;
    } msaa;

    struct
    {
        GLuint fbo;
        GLuint tex;
        GLuint stencil_rbo;
    } resolve;
};

static uint32_t render_target_bpp(enum render_target_fmt fmt)
{
    switch (fmt)
    {
    case render_target_fmt_srgb8:   { return 4U; }
    case render_target_fmt_rgba8:   { return 4U; }
    case render_target_fmt_rgba16f: { return 8U; }
    case render_target_fmt_r8:      { return 1U; }
    default: { assert(false); return 4U; }
    }
}

static inline bool render_target_is_linear_fmt(enum render_target_fmt fmt)
{
    return fmt == render_target_fmt_srgb8 || fmt == render_target_fmt_rgba16f;
}

static bool render_target_blur_fmt_compat(
        enum render_target_fmt dst,
        enum render_target_fmt src,
        enum render_target_fmt scratch)
{
    if (src == dst && dst == scratch) return true;
    return render_target_is_linear_fmt(src)
        && render_target_is_linear_fmt(dst)
        && render_target_is_linear_fmt(scratch);
}

static GLenum render_target_gl_fmt(enum render_target_fmt fmt)
{
    switch (fmt)
    {
    case render_target_fmt_srgb8:   { return GL_SRGB8_ALPHA8; }
    case render_target_fmt_rgba8:   { return GL_RGBA8; }
    case render_target_fmt_rgba16f: { return GL_RGBA16F; }
    case render_target_fmt_r8:      { return GL_R8; }
    default: { assert(false); return GL_SRGB8_ALPHA8; }
    }
}

static bool render_target_is_active(const struct render_target *t)
{
    for (size_t i = 1; i <= render.pass_idx; ++i)
        if (render.passes[i].target == t) return true;
    return false;
}

static GLuint render_target_draw_fbo(const struct render_target *t)
{
    if (!t) return 0;
    return t->samples > 0 ? t->msaa.fbo : t->resolve.fbo;
}

static void render_target_init_gl(struct render_target *t)
{
    assert(t->viewport.w > 0 && t->viewport.h > 0);
    if (!engine_has_gl()) {
        t->resolve.tex = 1U;
        return;
    }

    GLenum internal_fmt = render_target_gl_fmt(t->fmt);
    GLsizei w = (GLsizei) t->viewport.w;
    GLsizei h = (GLsizei) t->viewport.h;

    t->resolve.tex = render_gl_make_tex(internal_fmt, w, h, 1, GL_LINEAR, GL_LINEAR);

    if (t->samples == 0 && t->stencil) {
        glCreateRenderbuffers(1, &t->resolve.stencil_rbo);
        glNamedRenderbufferStorage(t->resolve.stencil_rbo, GL_STENCIL_INDEX8, w, h);
    }
    t->resolve.fbo = render_gl_make_fbo(
            t->resolve.tex, 0, t->resolve.stencil_rbo, "fbo:resolve");

    if (t->samples > 0) {
        glCreateRenderbuffers(1, &t->msaa.color_rbo);
        glNamedRenderbufferStorageMultisample(
                t->msaa.color_rbo, t->samples, internal_fmt, w, h);

        glCreateFramebuffers(1, &t->msaa.fbo);
        glNamedFramebufferRenderbuffer(
                t->msaa.fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->msaa.color_rbo);

        if (t->stencil) {
            glCreateRenderbuffers(1, &t->msaa.stencil_rbo);
            glNamedRenderbufferStorageMultisample(
                    t->msaa.stencil_rbo, t->samples, GL_STENCIL_INDEX8, w, h);
            glNamedFramebufferRenderbuffer(
                    t->msaa.fbo, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t->msaa.stencil_rbo);
        }

        GLenum status = glCheckNamedFramebufferStatus(t->msaa.fbo, GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
            failf("[gl:fbo] incomplete msaa framebuffer (0x%x)", status);
    }

    uint64_t px = (uint64_t) w * (uint64_t) h;
    uint64_t bpp = (uint64_t) render_target_bpp(t->fmt);
    uint64_t bytes = px * bpp;
    if (t->samples == 0 && t->stencil) bytes += px;
    if (t->samples > 0) {
        bytes += (uint64_t) t->samples * px * bpp;
        if (t->stencil) bytes += (uint64_t) t->samples * px;
    }
    t->vram.bytes = (size_t) bytes;
    perf_vram_add(t->vram.cat, t->vram.bytes);
}

static void render_target_destroy_gl(struct render_target *t)
{
    if (engine_has_gl()) {
        if (t->vram.bytes) perf_vram_sub(t->vram.cat, t->vram.bytes);
        if (t->msaa.fbo) glDeleteFramebuffers(1, &t->msaa.fbo);
        if (t->msaa.color_rbo) glDeleteRenderbuffers(1, &t->msaa.color_rbo);
        if (t->msaa.stencil_rbo) glDeleteRenderbuffers(1, &t->msaa.stencil_rbo);

        if (t->resolve.fbo) glDeleteFramebuffers(1, &t->resolve.fbo);
        if (t->resolve.tex) glDeleteTextures(1, &t->resolve.tex);
        if (t->resolve.stencil_rbo) glDeleteRenderbuffers(1, &t->resolve.stencil_rbo);
    }

    t->vram.bytes = 0;
    t->msaa = (typeof(t->msaa)) {0};
    t->resolve = (typeof(t->resolve)) {0};
}

void render_target_free(struct render_target *t)
{
    if (!t) return;
    assert(!render_target_is_active(t));
    render_target_destroy_gl(t);
    mem_free(t);
}

[[gnu::noipa]]
struct render_target *render_target_alloc(struct render_target_opts opts)
{
    assert(opts.viewport.w > 0 && opts.viewport.h > 0);
    assert(opts.viewport.w <= INT32_MAX && opts.viewport.h <= INT32_MAX);
    assert(opts.fmt <= render_target_fmt_r8);

    if (rect_is_nil(opts.area))
        opts.area = make_rect(0, 0, opts.viewport.w, opts.viewport.h);
    assert(opts.area.w > 0 && opts.area.h > 0);

    opts.scale.x = f32_pos_or(opts.scale.x, 1.0f);
    opts.scale.y = f32_pos_or(opts.scale.y, 1.0f);

    uint8_t samples = opts.samples;
    if (!engine_has_gl()) {
        samples = 0;
    }
    else if (samples > 0) {
        GLint max_samples = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
        if (max_samples <= 0) samples = 0;
        else samples = (uint8_t) locus_min((GLint) samples, locus_min(max_samples, (GLint) UINT8_MAX));
    }

    static uint64_t next_rt_id = 0U;
    struct render_target *t = mem_alloc_t(t);
    *t = (struct render_target) {
        .id = ++next_rt_id,
        .gen = 1U,
        .viewport = opts.viewport,
        .area = opts.area,
        .scale = opts.scale,
        .fmt = opts.fmt,
        .vram = { .cat = opts.vram_cat ? opts.vram_cat : engine_vram_offscreen_fbos },
        .samples = samples,
        .stencil = opts.stencil,
    };

    render_target_init_gl(t);
    return t;
}

void render_target_resize(struct render_target *t, struct dim viewport, struct rect area)
{
    assert(t);
    assert(!render_target_is_active(t));
    assert(viewport.w > 0 && viewport.h > 0);
    assert(viewport.w <= INT32_MAX && viewport.h <= INT32_MAX);

    if (rect_is_nil(area))
        area = make_rect(0, 0, viewport.w, viewport.h);
    assert(area.w > 0 && area.h > 0);

    t->area = area;
    if (t->viewport.w == viewport.w && t->viewport.h == viewport.h)
        return;

    t->viewport = viewport;
    t->gen++;
    render_target_destroy_gl(t);
    render_target_init_gl(t);
}

static uint64_t render_target_id(const struct render_target *t)
{
    return t ? t->id : 0U;
}

static uint64_t render_target_gen(const struct render_target *t)
{
    return t ? t->gen : 0U;
}

struct dim render_target_viewport(const struct render_target *t)
{
    assert(t);
    return t->viewport;
}

struct rect render_target_area(const struct render_target *t)
{
    assert(t);
    return t->area;
}

uint32_t render_target_tex(const struct render_target *t)
{
    assert(t);
    return (uint32_t) t->resolve.tex;
}

void render_target_begin(struct render_target *t, struct rgba clear)
{
    assert(t);
    assert(render.pass_idx + 1 < render_pass_cap);
    assert(!render_target_is_active(t));

    render.pass_idx++;
    struct render_pass *pass = render_active_pass();
    render_pass_reset(pass);
    pass->target = t;
    pass->prev_view = engine_view_push((struct engine_view) {
        .area = t->area,
        .win = rect_dim(t->area),
        .viewport = t->viewport,
        .scale = t->scale,
    });
    if (!engine_has_gl()) return;

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, render_target_draw_fbo(t));
    glViewport(0, 0, (GLsizei) t->viewport.w, (GLsizei) t->viewport.h);
    glDisable(GL_SCISSOR_TEST);

    float col[4] = {0};
    if (render_target_is_linear_fmt(t->fmt)) {
        rgba_to_linear_premul(clear, col);
    }
    else {
        float a = (float) clear.a / 255.0f;
        col[0] = ((float) clear.r / 255.0f) * a;
        col[1] = ((float) clear.g / 255.0f) * a;
        col[2] = ((float) clear.b / 255.0f) * a;
        col[3] = a;
    }

    glClearColor(col[0], col[1], col[2], col[3]);
    glClear(GL_COLOR_BUFFER_BIT | (t->stencil ? GL_STENCIL_BUFFER_BIT : 0));
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
}

void render_target_end(void)
{
    assert(render.pass_idx > 0);
    struct render_pass *pass = render_active_pass();
    struct render_target *t = pass->target;
    assert(t);

    render_draw();

    if (t->samples > 0 && engine_has_gl()) {
        glDisable(GL_SCISSOR_TEST);
        glBlitNamedFramebuffer(
                t->msaa.fbo, t->resolve.fbo,
                0, 0, (GLint) t->viewport.w, (GLint) t->viewport.h,
                0, 0, (GLint) t->viewport.w, (GLint) t->viewport.h,
                GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    struct engine_view prev_view = pass->prev_view;
    render_pass_reset(pass);
    render.pass_idx--;
    engine_view_pop(prev_view);
    t->gen++;

    if (!engine_has_gl()) return;

    const struct render_pass *parent = render_active_pass();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, render_target_draw_fbo(parent->target));

    struct dim vp = engine_viewport();
    if (vp.w > 0 && vp.h > 0)
        glViewport(0, 0, (GLsizei) vp.w, (GLsizei) vp.h);
}

static inline uint8_t render_unpremul_u8(uint8_t c, uint8_t a)
{
    uint32_t v = ((uint32_t) c * 255U + (uint32_t) (a / 2U)) / (uint32_t) a;
    return (uint8_t) locus_min(v, 255U);
}

struct image render_target_read(const struct render_target *t)
{
    assert(t);
    assert(!render_target_is_active(t));
    if (!engine_has_gl()) return (struct image) {0};

    if (t->viewport.w <= 0 || t->viewport.h <= 0)
        return (struct image) {0};

    struct image img = image_new((uint32_t) t->viewport.w, (uint32_t) t->viewport.h);
    if (image_is_nil(img)) return img;

    GLint prev_read = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, t->resolve.fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);

    size_t px_len = (size_t) img.w * (size_t) img.h;
    switch (t->fmt)
    {

    case render_target_fmt_srgb8: {
        glReadPixels(
                0, 0, (GLsizei) img.w, (GLsizei) img.h,
                GL_RGBA, GL_UNSIGNED_BYTE, img.px);
        for (size_t i = 0; i < px_len; ++i)
            img.px[i] = rgba_unpremul_srgb_u8(img.px[i]);
        break;
    }

    case render_target_fmt_rgba8: {
        glReadPixels(
                0, 0, (GLsizei) img.w, (GLsizei) img.h,
                GL_RGBA, GL_UNSIGNED_BYTE, img.px);
        for (size_t i = 0; i < px_len; ++i) {
            struct rgba c = img.px[i];
            if (!c.a) img.px[i] = rgba_nil();
            else if (c.a < 255) {
                img.px[i] = make_rgba(
                        render_unpremul_u8(c.r, c.a),
                        render_unpremul_u8(c.g, c.a),
                        render_unpremul_u8(c.b, c.a),
                        c.a);
            }
        }
        break;
    }

    case render_target_fmt_rgba16f: {
        float *tmp = mem_array_alloc_t(*tmp, px_len * 4);
        assert(tmp);
        glReadPixels(
                0, 0, (GLsizei) img.w, (GLsizei) img.h,
                GL_RGBA, GL_FLOAT, tmp);
        for (size_t i = 0; i < px_len; ++i)
            img.px[i] = rgba_unpremul_srgb(&tmp[i * 4]);
        mem_free(tmp);
        break;
    }

    case render_target_fmt_r8: {
        uint8_t *tmp = mem_array_alloc_t(*tmp, px_len);
        assert(tmp);
        glReadPixels(
                0, 0, (GLsizei) img.w, (GLsizei) img.h,
                GL_RED, GL_UNSIGNED_BYTE, tmp);
        for (size_t i = 0; i < px_len; ++i) {
            uint8_t v = tmp[i];
            img.px[i] = make_rgba(v, v, v, 255);
        }
        mem_free(tmp);
        break;
    }

    default: { assert(false); }
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) prev_read);
    image_flip_y(&img);
    return img;
}

void render_target_draw(
        render_layer layer, const struct render_target *t,
        struct rect dst, struct render_tex_opts opts)
{
    assert(t);
    assert(!render_target_is_active(t));
    if (uv_is_nil(opts.uv)) opts.uv = uv_fbo();
    render_tex(layer, render_target_tex(t), dst, opts);
}

struct render_blur_gl_saved
{
    GLint draw_fbo;
    GLint vp[4];
    GLint tex0;
    GLint vao;
    GLint prog;
    bool scissor;
    bool blend;
    bool srgb;
};

static struct render_blur_gl_saved render_blur_gl_save(void)
{
    struct render_blur_gl_saved st = {0};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &st.draw_fbo);
    glGetIntegerv(GL_VIEWPORT, st.vp);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 0, &st.tex0);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &st.vao);
    glGetIntegerv(GL_CURRENT_PROGRAM, &st.prog);
    st.scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    st.blend = glIsEnabled(GL_BLEND) == GL_TRUE;
    st.srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
    return st;
}

static void render_blur_gl_restore(struct render_blur_gl_saved *st)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) st->draw_fbo);
    glViewport(st->vp[0], st->vp[1], st->vp[2], st->vp[3]);
    glBindTextureUnit(0, (GLuint) st->tex0);
    glBindVertexArray((GLuint) st->vao);
    glUseProgram((GLuint) st->prog);

    if (st->scissor) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);

    if (st->blend) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);

    if (st->srgb) glEnable(GL_FRAMEBUFFER_SRGB);
    else glDisable(GL_FRAMEBUFFER_SRGB);
}

static struct render_blur_locs render_blur_query_locs(GLuint prog)
{
    if (render.gl.blur.prog != prog) {
        render.gl.blur = (struct render_blur_locs) {
            .prog = prog,
            .u_inv_dst = glGetUniformLocation(prog, "u_inv_dst"),
            .u_dir_step = glGetUniformLocation(prog, "u_dir_step"),
            .u_radius = glGetUniformLocation(prog, "u_radius"),
        };
    }
    return render.gl.blur;
}

static void render_blur_pass(
        const struct render_blur_locs *locs,
        const struct render_target *out_rt,
        GLuint in_tex,
        float step_x,
        float step_y,
        float radius_px)
{
    GLsizei w = (GLsizei) out_rt->viewport.w;
    GLsizei h = (GLsizei) out_rt->viewport.h;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, out_rt->resolve.fbo);
    glViewport(0, 0, w, h);
    glBindTextureUnit(0, in_tex);
    glUniform2f(locs->u_inv_dst, 1.0f / (float) w, 1.0f / (float) h);
    glUniform2f(locs->u_dir_step, step_x, step_y);
    glUniform1f(locs->u_radius, radius_px);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    perf_count_render_draw(1U, 0U, 1U);
}

void render_target_blur(
        struct render_target *dst,
        const struct render_target *src,
        struct render_target *scratch,
        float radius_px)
{
    assert(dst && src && scratch);
    assert(scratch != src && scratch != dst);
    assert(dst->samples == 0 && scratch->samples == 0);
    assert(!dst->msaa.fbo && !scratch->msaa.fbo);
    assert(dst->viewport.w > 0 && dst->viewport.h > 0);
    assert(src->viewport.w > 0 && src->viewport.h > 0);
    assert(dst->viewport.w == scratch->viewport.w && dst->viewport.h == scratch->viewport.h);
    assert(radius_px >= 0.0f && isfinite(radius_px));
    assert(render_target_blur_fmt_compat(dst->fmt, src->fmt, scratch->fmt));
    assert(!render_target_is_active(src));
    assert(!render_target_is_active(dst));
    assert(!render_target_is_active(scratch));
    if (!engine_has_gl()) return;

    if (radius_px <= 0.0f && src == dst) return;

    enum engine_perf_stage stage = perf_active_gpu_stage();
    engine_perf_scope(
            (stage < engine_perf_stage_len) ? stage : engine_perf_stage_blur_below,
            true);

    locus_cleanup(render_blur_gl_restore) struct render_blur_gl_saved saved = render_blur_gl_save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_FRAMEBUFFER_SRGB);

    GLuint prog = shader_get(shader_blur)->id;
    struct render_blur_locs locs = render_blur_query_locs(prog);
    glUseProgram(prog);
    glBindVertexArray(render.gl.quad.vao);

    if (radius_px <= 0.0f) {
        render_blur_pass(&locs, dst, src->resolve.tex, 0.0f, 0.0f, 0.0f);
        dst->gen++;
        return;
    }

    float step_x = 1.0f / (float) scratch->viewport.w;
    float step_y = 1.0f / (float) dst->viewport.h;
    render_blur_pass(&locs, scratch, src->resolve.tex, step_x, 0.0f, radius_px);
    scratch->gen++;
    render_blur_pass(&locs, dst, scratch->resolve.tex, 0.0f, step_y, radius_px);
    dst->gen++;
}
