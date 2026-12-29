/* textures.c
   Remi Attab (remi.attab@gmail.com), 26 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// textures
// -----------------------------------------------------------------------------

static_assert(sizeof(struct rgba) == 4);
static_assert(sizeof(GLuint) == sizeof(uint32_t));

static GLint textures_gl_wrap(enum render_wrap wrap)
{
    switch (wrap)
    {
    case render_wrap_clamp:  { return GL_CLAMP_TO_EDGE; }
    case render_wrap_repeat: { return GL_REPEAT; }
    case render_wrap_mirror: { return GL_MIRRORED_REPEAT; }
    default: { assert(false); return GL_CLAMP_TO_EDGE; }
    }
}

static GLint textures_gl_min_filter(enum render_filter filter, bool mipmaps)
{
    switch (filter)
    {
    case render_filter_linear:  { return mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR; }
    case render_filter_nearest: { return mipmaps ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST; }
    default: { assert(false); return GL_LINEAR; }
    }
}

static GLint textures_gl_mag_filter(enum render_filter filter)
{
    switch (filter)
    {
    case render_filter_linear:  { return GL_LINEAR; }
    case render_filter_nearest: { return GL_NEAREST; }
    default: { assert(false); return GL_LINEAR; }
    }
}

static inline struct rgba textures_premul_px(struct rgba c, bool linear_color)
{
    if (!c.a) return rgba_nil();
    if (c.a == 255) return c;

    if (linear_color) {
        return make_rgba(
                (uint8_t) (((uint32_t) c.r * c.a + 127U) / 255U),
                (uint8_t) (((uint32_t) c.g * c.a + 127U) / 255U),
                (uint8_t) (((uint32_t) c.b * c.a + 127U) / 255U),
                c.a);
    }

    float lin[4] = {0};
    rgba_to_linear_premul(c, lin);
    return make_rgba(
            linear_to_srgb_u8(lin[0]),
            linear_to_srgb_u8(lin[1]),
            linear_to_srgb_u8(lin[2]),
            c.a);
}

static uint64_t textures_mip_bytes(
        uint32_t w, uint32_t h, GLsizei levels, uint32_t bpp)
{
    uint64_t total = 0;
    uint32_t lw = w;
    uint32_t lh = h;
    for (GLsizei l = 0; l < levels; ++l) {
        total += (uint64_t) lw * (uint64_t) lh * (uint64_t) bpp;
        lw = locus_max(lw >> 1, 1U);
        lh = locus_max(lh >> 1, 1U);
    }
    return total;
}

uint32_t render_tex_alloc(const struct image *img, struct render_tex_alloc_opts opts)
{
    assert(img && !image_is_nil(*img));
    assert(img->w <= INT32_MAX && img->h <= INT32_MAX);
    if (!engine_has_gl()) return 1U;

    size_t px_len = (size_t) img->w * (size_t) img->h;
    struct rgba *buf = mem_array_alloc_t(*buf, px_len);
    assert(buf);
    for (size_t i = 0; i < px_len; ++i)
        buf[i] = textures_premul_px(img->px[i], opts.linear_color);

    GLenum internal_fmt = opts.linear_color ? GL_RGBA8 : GL_SRGB8_ALPHA8;
    GLsizei levels = opts.no_mipmaps ? 1 : (GLsizei) stdc_bit_width(locus_max(img->w, img->h));

    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, levels, internal_fmt, (GLsizei) img->w, (GLsizei) img->h);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(
            tex, 0, 0, 0, (GLsizei) img->w, (GLsizei) img->h,
            GL_RGBA, GL_UNSIGNED_BYTE, buf);
    mem_free(buf);

    if (levels > 1) glGenerateTextureMipmap(tex);

    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, textures_gl_wrap(opts.wrap_x));
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, textures_gl_wrap(opts.wrap_y));
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, textures_gl_min_filter(opts.filter, levels > 1));
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, textures_gl_mag_filter(opts.filter));

    perf_vram_tex_add(tex, opts.vram_cat, textures_mip_bytes(img->w, img->h, levels, 4U));
    return (uint32_t) tex;
}

static uint32_t textures_r8_alloc_cat(
        uint32_t w, uint32_t h, enum engine_vram_cat cat)
{
    assert(w > 0 && h > 0 && w <= INT32_MAX && h <= INT32_MAX);
    if (!engine_has_gl()) return 1U;

    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_R8, (GLsizei) w, (GLsizei) h);

    const uint8_t zero = 0;
    glClearTexImage(tex, 0, GL_RED, GL_UNSIGNED_BYTE, &zero);

    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    perf_vram_tex_add(tex, cat, (uint64_t) w * (uint64_t) h);
    return (uint32_t) tex;
}

uint32_t render_tex_r8_alloc(uint32_t w, uint32_t h)
{
    return textures_r8_alloc_cat(w, h, engine_vram_other);
}

void render_tex_r8_update(
        uint32_t tex, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
        const uint8_t *px)
{
    if (!tex || !px || !w || !h || !engine_has_gl()) return;
    assert(x <= INT32_MAX && y <= INT32_MAX && w <= INT32_MAX && h <= INT32_MAX);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(
            (GLuint) tex, 0, (GLint) x, (GLint) y, (GLsizei) w, (GLsizei) h,
            GL_RED, GL_UNSIGNED_BYTE, px);
}

void render_tex_free(uint32_t tex)
{
    if (!tex || !engine_has_gl()) return;

    perf_vram_tex_del((GLuint) tex);
    GLuint id = (GLuint) tex;
    glDeleteTextures(1, &id);
}
