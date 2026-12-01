/* fonts.c
   Remi Attab (remi.attab@gmail.com), 30 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// config & state
// -----------------------------------------------------------------------------

constexpr uint16_t font_atlas_w = 2048;
constexpr uint16_t font_atlas_h = 2048;
constexpr uint16_t font_atlas_pad = 1;
constexpr uint16_t font_sdf_px = 48;

struct font_cache_px
{
    uint16_t x, y;
};

struct font_glyph
{
    uint32_t gid;
    int32_t bearing_x;
    int32_t bearing_y;
    uint32_t bmp_w;
    uint32_t bmp_h;
    float advance;
    float u0, v0, u1, v1;
};

static struct
{
    bool ft_init;
    FT_Library ft;
    FT_Face faces[font_face_len];
    struct font_cache_px face_px[font_face_len];

    GLuint tex;
    bool atlas_full;
    uint16_t shelf_x, shelf_y, shelf_h;
    uint8_t *scratch;
    size_t scratch_cap;

    struct htable glyph_map;
    struct font_glyph *glyphs;
    size_t glyph_len, glyph_cap;

    bool test_mode;
    bool test_has_metrics;
    struct font_metrics test_metrics;
    struct htable test_advances;
    struct htable test_kernings;
} fonts = {0};


#define ft_err(p)                                                       \
    ({                                                                  \
        typeof(p) err = (p);                                            \
        if (unlikely(err)) {                                            \
            fprintf(stderr, "ft-error<%s, %u> %s: %s (%d)\n",           \
                    __FILE__, __LINE__, #p,                             \
                    FT_Error_String(err) ?: "nil", err);                \
            abort();                                                    \
        }                                                               \
        err;                                                            \
    })


// -----------------------------------------------------------------------------
// db
// -----------------------------------------------------------------------------

static constexpr uint8_t db_font_mono_regular[] = {
#embed "res/font/IbmPlexMonoRegular.otf"
};

static constexpr uint8_t db_font_mono_bold[] = {
#embed "res/font/IbmPlexMonoBold.otf"
};

static constexpr uint8_t db_font_mono_italic[] = {
#embed "res/font/IbmPlexMonoItalic.otf"
};

struct font_asset
{
    const uint8_t *data;
    size_t len;
};

static const struct font_asset fonts_assets[font_face_len] = {
    [font_face_ui]          = { db_font_mono_regular, sizeof(db_font_mono_regular) },
    [font_face_ui_bold]     = { db_font_mono_bold,    sizeof(db_font_mono_bold) },
    [font_face_ui_italic]   = { db_font_mono_italic,  sizeof(db_font_mono_italic) },
    [font_face_mono]        = { db_font_mono_regular, sizeof(db_font_mono_regular) },
    [font_face_mono_bold]   = { db_font_mono_bold,    sizeof(db_font_mono_bold) },
    [font_face_mono_italic] = { db_font_mono_italic,  sizeof(db_font_mono_italic) },
};


// -----------------------------------------------------------------------------
// utf8 & keys
// -----------------------------------------------------------------------------

static uint32_t font_utf8_next(const char **it, const char *end)
{
    assert(*it < end);
    const uint8_t *p = (const uint8_t *) *it;
    size_t avail = (size_t) (end - *it);
    uint8_t b0 = p[0];

    if (b0 < 0x80) {
        *it += 1;
        return b0;
    }

    if ((b0 & 0xE0) == 0xC0 && avail >= 2) {
        uint8_t b1 = p[1];
        if ((b1 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x1F) << 6) | (uint32_t) (b1 & 0x3F);
            if (cp >= 0x80) {
                *it += 2;
                return cp;
            }
        }
    }
    else if ((b0 & 0xF0) == 0xE0 && avail >= 3) {
        uint8_t b1 = p[1], b2 = p[2];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x0F) << 12)
                        | ((uint32_t) (b1 & 0x3F) << 6)
                        | (uint32_t) (b2 & 0x3F);
            if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                *it += 3;
                return cp;
            }
        }
    }
    else if ((b0 & 0xF8) == 0xF0 && avail >= 4) {
        uint8_t b1 = p[1], b2 = p[2], b3 = p[3];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x07) << 18)
                        | ((uint32_t) (b1 & 0x3F) << 12)
                        | ((uint32_t) (b2 & 0x3F) << 6)
                        | (uint32_t) (b3 & 0x3F);
            if (cp >= 0x10000 && cp <= 0x10FFFF) {
                *it += 4;
                return cp;
            }
        }
    }

    *it += 1;
    return 0xFFFD;
}

static inline uint64_t font_glyph_key(
        enum font_face face, enum font_mode mode,
        struct font_cache_px cache_px, uint32_t cp)
{
    assert(face > font_face_nil && face < font_face_len);
    assert(face < 16);
    assert(mode <= font_mode_sdf);
    assert(cache_px.x >= 1 && cache_px.x <= 4095);
    assert(cache_px.y >= 1 && cache_px.y <= 4095);
    assert(cp <= 0x1FFFFFU);

    return ((uint64_t) face << 47)
         | ((uint64_t) mode << 45)
         | ((uint64_t) cache_px.x << 33)
         | ((uint64_t) cache_px.y << 21)
         | (uint64_t) cp;
}

static inline uint64_t font_test_adv_key(uint32_t cp)
{
    return (uint64_t) cp + 1ULL;
}

static inline uint64_t font_test_kern_key(uint32_t left, uint32_t right)
{
    return (((uint64_t) (left & 0xFFFFFFU)) << 24)
         | ((uint64_t) (right & 0xFFFFFFU))
         | (1ULL << 48);
}


// -----------------------------------------------------------------------------
// lifecycle & atlas
// -----------------------------------------------------------------------------

static struct engine_scale fonts_scale(void)
{
    struct engine_scale scale = engine_scale();
    if (scale.x <= 0.0f) scale.x = 1.0f;
    if (scale.y <= 0.0f) scale.y = 1.0f;
    return scale;
}

static struct font_cache_px fonts_cache_px(struct font_spec spec)
{
    if (spec.mode == font_mode_sdf)
        return (struct font_cache_px) { .x = font_sdf_px, .y = font_sdf_px };

    struct engine_scale scale = fonts_scale();
    long px_x = lround((double) spec.px * (double) scale.x);
    long px_y = lround((double) spec.px * (double) scale.y);
    return (struct font_cache_px) {
        .x = (uint16_t) locus_bound(px_x, 1L, 4095L),
        .y = (uint16_t) locus_bound(px_y, 1L, 4095L),
    };
}

static double fonts_advance_scale(struct font_spec spec)
{
    if (spec.mode == font_mode_sdf)
        return (double) spec.px / (double) font_sdf_px;
    return 1.0 / (double) fonts_scale().x;
}

static void fonts_ensure_ft(void)
{
    if (fonts.ft_init) return;

    ft_err(FT_Init_FreeType(&fonts.ft));
    for (enum font_face f = 1; f < font_face_len; ++f) {
        const struct font_asset *asset = &fonts_assets[f];
        assert(asset->data && asset->len);

        FT_Open_Args args = {
            .flags = FT_OPEN_MEMORY,
            .memory_base = asset->data,
            .memory_size = (FT_Long) asset->len,
        };
        ft_err(FT_Open_Face(fonts.ft, &args, 0, &fonts.faces[f]));
        assert(FT_IS_SCALABLE(fonts.faces[f]));
    }

    fonts.shelf_x = font_atlas_pad;
    fonts.shelf_y = font_atlas_pad;
    fonts.shelf_h = 0;
    fonts.ft_init = true;
}

static void fonts_ensure_gl(void)
{
    if (!engine_has_gl() || fonts.tex) return;

    size_t sz = (size_t) font_atlas_w * (size_t) font_atlas_h;
    uint8_t *zeros = mem_array_alloc_t(*zeros, sz);

    glGenTextures(1, &fonts.tex);
    glBindTexture(GL_TEXTURE_2D, fonts.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(
            GL_TEXTURE_2D, 0,
            GL_R8, font_atlas_w, font_atlas_h, 0,
            GL_RED, GL_UNSIGNED_BYTE, zeros);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    mem_free(zeros);
}

static GLuint fonts_tex(void)
{
    fonts_ensure_gl();
    return fonts.tex;
}

static void fonts_init(void)
{
    fonts_ensure_ft();
    fonts_ensure_gl();
}

static void fonts_close(void)
{
    if (fonts.tex && engine_has_gl())
        glDeleteTextures(1, &fonts.tex);

    htable_free(&fonts.glyph_map);
    mem_free(fonts.glyphs);
    mem_free(fonts.scratch);
    font_test_clear_overrides();

    for (enum font_face f = 1; f < font_face_len; ++f) {
        if (fonts.faces[f]) FT_Done_Face(fonts.faces[f]);
    }
    if (fonts.ft) FT_Done_FreeType(fonts.ft);

    fonts = (typeof(fonts)) {0};
}

static void fonts_test_init(void)
{
    font_test_clear_overrides();
    fonts.test_mode = true;
    fonts.test_has_metrics = true;
    fonts.test_metrics = (struct font_metrics) {
        .line_h = 16,
        .ascent = 12,
        .descent = 4,
        .space_w = 8,
        .mono_w = 8,
    };
}

static void fonts_test_close(void)
{
    fonts_close();
}

static void fonts_set_px(enum font_face face, struct font_cache_px cache_px)
{
    if (fonts.face_px[face].x == cache_px.x && fonts.face_px[face].y == cache_px.y)
        return;
    ft_err(FT_Set_Pixel_Sizes(fonts.faces[face], cache_px.x, cache_px.y));
    fonts.face_px[face] = cache_px;
}

static void fonts_upload_glyph(uint16_t ax, uint16_t ay, const FT_Bitmap *bmp)
{
    if (!engine_has_gl() || !bmp->width || !bmp->rows) return;
    fonts_ensure_gl();

    size_t sz = (size_t) bmp->width * (size_t) bmp->rows;
    if (sz > fonts.scratch_cap) {
        size_t old = fonts.scratch_cap;
        if (!fonts.scratch_cap) fonts.scratch_cap = 4096;
        while (fonts.scratch_cap < sz) fonts.scratch_cap *= 2;
        fonts.scratch = mem_array_realloc_t(fonts.scratch, old, fonts.scratch_cap);
    }

    const uint8_t *src_base = bmp->pitch >= 0
        ? bmp->buffer
        : bmp->buffer + (ptrdiff_t) (bmp->rows - 1) * (-(ptrdiff_t) bmp->pitch);
    for (uint32_t y = 0; y < bmp->rows; ++y) {
        const uint8_t *row_src = src_base + (ptrdiff_t) y * (ptrdiff_t) bmp->pitch;
        memcpy(fonts.scratch + ((size_t) y * bmp->width), row_src, bmp->width);
    }

    glBindTexture(GL_TEXTURE_2D, fonts.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(
            GL_TEXTURE_2D, 0,
            (GLint) ax, (GLint) ay, (GLsizei) bmp->width, (GLsizei) bmp->rows,
            GL_RED, GL_UNSIGNED_BYTE, fonts.scratch);
    glBindTexture(GL_TEXTURE_2D, 0);
}

static const struct font_glyph *fonts_glyph(struct font_spec spec, uint32_t cp)
{
    assert(spec.face > font_face_nil && spec.face < font_face_len);
    assert(spec.px > 0);
    fonts_ensure_ft();

    struct font_cache_px cache_px = fonts_cache_px(spec);
    uint64_t key = font_glyph_key(spec.face, spec.mode, cache_px, cp);
    struct htable_ret cached = htable_get(&fonts.glyph_map, key);
    if (cached.ok) return &fonts.glyphs[cached.value];

    FT_Face face = fonts.faces[spec.face];
    fonts_set_px(spec.face, cache_px);

    FT_UInt gid = FT_Get_Char_Index(face, cp);
    ft_err(FT_Load_Glyph(face, gid, FT_LOAD_DEFAULT));
    FT_GlyphSlot slot = face->glyph;

    if (spec.mode == font_mode_sdf) {
        FT_Error sdf_err = FT_Render_Glyph(slot, FT_RENDER_MODE_SDF);
        if (sdf_err) {
            ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL));
            ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_SDF));
        }
    }
    else {
        ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL));
    }

    FT_Bitmap *bmp = &slot->bitmap;
    struct font_glyph entry = {
        .gid = gid,
        .bearing_x = slot->bitmap_left,
        .bearing_y = slot->bitmap_top,
        .advance = (float) ((double) slot->advance.x / 64.0),
    };

    if (bmp->width > 0 && bmp->rows > 0) {
        assert(bmp->pixel_mode == FT_PIXEL_MODE_GRAY);
        uint32_t bw = bmp->width;
        uint32_t bh = bmp->rows;

        if (bw + (2U * font_atlas_pad) > font_atlas_w
                || bh + (2U * font_atlas_pad) > font_atlas_h)
        {
            errf("font glyph U+%04X (%ux%u) exceeds atlas (%ux%u)",
                    cp, bw, bh, font_atlas_w, font_atlas_h);
            return nullptr;
        }

        uint32_t sx = fonts.shelf_x;
        uint32_t sy = fonts.shelf_y;
        uint32_t sh = fonts.shelf_h;
        if (sx + bw + font_atlas_pad > font_atlas_w) {
            sx = font_atlas_pad;
            sy += sh + font_atlas_pad;
            sh = 0;
        }

        if (sy + bh + font_atlas_pad > font_atlas_h) {
            if (!fonts.atlas_full) {
                fonts.atlas_full = true;
                errf("font atlas (%ux%u) full", font_atlas_w, font_atlas_h);
            }
            return nullptr;
        }

        fonts.shelf_x = (uint16_t) (sx + bw + font_atlas_pad);
        fonts.shelf_y = (uint16_t) sy;
        fonts.shelf_h = locus_max((uint16_t) sh, (uint16_t) bh);

        fonts_upload_glyph((uint16_t) sx, (uint16_t) sy, bmp);

        entry.bmp_w = bw;
        entry.bmp_h = bh;
        entry.u0 = (float) sx / (float) font_atlas_w;
        entry.v0 = (float) sy / (float) font_atlas_h;
        entry.u1 = (float) (sx + bw) / (float) font_atlas_w;
        entry.v1 = (float) (sy + bh) / (float) font_atlas_h;
    }

    if (fonts.glyph_len == fonts.glyph_cap) {
        size_t old = fonts.glyph_cap;
        fonts.glyph_cap = fonts.glyph_cap ? fonts.glyph_cap * 2 : 128;
        fonts.glyphs = mem_array_realloc_t(fonts.glyphs, old, fonts.glyph_cap);
    }

    size_t idx = fonts.glyph_len++;
    fonts.glyphs[idx] = entry;
    struct htable_ret put_ret = htable_put(&fonts.glyph_map, key, idx);
    assert(put_ret.ok);

    return &fonts.glyphs[idx];
}

static double fonts_kern(
        struct font_spec spec,
        uint32_t prev_cp, uint32_t prev_gid,
        uint32_t cp, uint32_t gid)
{
    if (fonts.test_mode) {
        struct htable_ret ret = htable_get(&fonts.test_kernings, font_test_kern_key(prev_cp, cp));
        return ret.ok ? (double) (unit) ret.value : 0.0;
    }

    if (!prev_gid || !gid) return 0.0;

    FT_Face face = fonts.faces[spec.face];
    if (!FT_HAS_KERNING(face)) return 0.0;

    fonts_set_px(spec.face, fonts_cache_px(spec));

    FT_Vector delta = {0};
    ft_err(FT_Get_Kerning(face, prev_gid, gid, FT_KERNING_DEFAULT, &delta));
    return ((double) delta.x / 64.0) * fonts_advance_scale(spec);
}


// -----------------------------------------------------------------------------
// test hooks
// -----------------------------------------------------------------------------

static struct font_metrics fonts_test_effective_metrics(struct font_spec spec)
{
    if (fonts.test_has_metrics) return fonts.test_metrics;

    unit line_h = spec.px ? (unit) spec.px : 14;
    unit descent = line_h / 4;
    unit ascent = line_h - descent;
    unit char_w = locus_max((unit) 1, line_h / 2);
    return (struct font_metrics) {
        .line_h = line_h,
        .ascent = ascent,
        .descent = descent,
        .space_w = char_w,
        .mono_w = char_w,
    };
}

static double fonts_test_advance(struct font_metrics m, uint32_t cp)
{
    struct htable_ret ret = htable_get(&fonts.test_advances, font_test_adv_key(cp));
    if (ret.ok) return (double) (unit) ret.value;
    return cp == ' ' ? (double) m.space_w : (double) m.mono_w;
}

void font_test_set_metrics(struct font_metrics m)
{
    fonts.test_mode = true;
    fonts.test_has_metrics = true;
    fonts.test_metrics = m;
}

void font_test_set_advance(uint32_t codepoint, unit advance)
{
    fonts.test_mode = true;
    uint64_t key = font_test_adv_key(codepoint);
    if (!htable_put(&fonts.test_advances, key, (uint64_t) advance).ok) {
        struct htable_ret ret = htable_xchg(&fonts.test_advances, key, (uint64_t) advance);
        assert(ret.ok);
    }
}

void font_test_set_kerning(uint32_t left, uint32_t right, unit kern)
{
    fonts.test_mode = true;
    uint64_t key = font_test_kern_key(left, right);
    if (!htable_put(&fonts.test_kernings, key, (uint64_t) kern).ok) {
        struct htable_ret ret = htable_xchg(&fonts.test_kernings, key, (uint64_t) kern);
        assert(ret.ok);
    }
}

void font_test_clear_overrides(void)
{
    fonts.test_mode = false;
    fonts.test_has_metrics = false;
    fonts.test_metrics = (struct font_metrics) {0};
    htable_free(&fonts.test_advances);
    htable_free(&fonts.test_kernings);
}


// -----------------------------------------------------------------------------
// metrics, measure, cursor, & hit test
// -----------------------------------------------------------------------------

struct font_metrics font_metrics(struct font_spec spec)
{
    if (fonts.test_mode) return fonts_test_effective_metrics(spec);

    assert(spec.face > font_face_nil && spec.face < font_face_len);
    assert(spec.px > 0);
    fonts_ensure_ft();

    struct font_cache_px cache_px = fonts_cache_px(spec);
    fonts_set_px(spec.face, cache_px);

    FT_Face face = fonts.faces[spec.face];
    double y_scale = spec.mode == font_mode_raster
        ? (1.0 / (double) fonts_scale().y)
        : ((double) spec.px / (double) font_sdf_px);

    double phys_asc = (double) face->size->metrics.ascender / 64.0;
    double phys_desc = (double) (-face->size->metrics.descender) / 64.0;
    double phys_h = (double) face->size->metrics.height / 64.0;
    if (phys_desc < 0.0) phys_desc = 0.0;

    unit ascent = locus_max((unit) 1, (unit) lround(phys_asc * y_scale));
    unit descent = locus_max((unit) 0, (unit) lround(phys_desc * y_scale));
    unit line_h = locus_max(ascent + descent, (unit) lround(phys_h * y_scale));

    double adv_scale = fonts_advance_scale(spec);
    const struct font_glyph *sp = fonts_glyph(spec, ' ');
    double sp_adv = sp ? (double) sp->advance * adv_scale : (double) spec.px * 0.5;
    const struct font_glyph *zero = fonts_glyph(spec, '0');
    double zero_adv = zero ? (double) zero->advance * adv_scale : (double) spec.px * 0.5;

    return (struct font_metrics) {
        .line_h = line_h,
        .ascent = ascent,
        .descent = descent,
        .space_w = locus_max((unit) 1, (unit) lround(sp_adv)),
        .mono_w = locus_max((unit) 1, (unit) lround(zero_adv)),
    };
}

struct dim font_measure(struct font_spec spec, struct str s)
{
    struct font_metrics m = font_metrics(spec);
    if (!s.len) return make_dim(0, m.line_h);

    double adv_scale = !fonts.test_mode ? fonts_advance_scale(spec) : 1.0;

    double pen_x = 0.0;
    double max_w = 0.0;
    size_t lines = 1;
    uint32_t prev_cp = 0, prev_gid = 0;
    bool has_prev = false;

    const char *it = s.str;
    const char *end = s.str + s.len;
    while (it < end) {
        uint32_t cp = font_utf8_next(&it, end);
        if (cp == '\n') {
            max_w = locus_max(max_w, pen_x);
            pen_x = 0.0;
            has_prev = false;
            lines++;
            continue;
        }
        if (cp < 0x20) continue;

        if (fonts.test_mode) {
            if (has_prev) pen_x += fonts_kern(spec, prev_cp, 0, cp, 0);
            pen_x += fonts_test_advance(m, cp);
            prev_cp = cp;
            has_prev = true;
            continue;
        }

        const struct font_glyph *g = fonts_glyph(spec, cp);
        if (!g) {
            has_prev = false;
            continue;
        }
        if (has_prev) pen_x += fonts_kern(spec, prev_cp, prev_gid, cp, g->gid);
        pen_x += (double) g->advance * adv_scale;
        prev_cp = cp;
        prev_gid = g->gid;
        has_prev = true;
    }

    max_w = locus_max(max_w, pen_x);
    return make_dim((unit) lround(max_w), (unit) lines * m.line_h);
}

unit font_cursor_x(struct font_spec spec, struct str s, size_t byte_off)
{
    size_t clamped = locus_min(byte_off, s.len);
    if (!clamped) return 0;

    struct font_metrics m = font_metrics(spec);
    double adv_scale = !fonts.test_mode ? fonts_advance_scale(spec) : 1.0;

    double pen_x = 0.0;
    uint32_t prev_cp = 0, prev_gid = 0;
    bool has_prev = false;

    const char *it = s.str;
    const char *target = s.str + clamped;
    const char *end = s.str + s.len;
    while (it < target) {
        const char *next = it;
        uint32_t cp = font_utf8_next(&next, end);
        if (next > target) break;
        it = next;
        if (cp < 0x20) continue;

        if (fonts.test_mode) {
            if (has_prev) pen_x += fonts_kern(spec, prev_cp, 0, cp, 0);
            pen_x += fonts_test_advance(m, cp);
            prev_cp = cp;
            has_prev = true;
            continue;
        }

        const struct font_glyph *g = fonts_glyph(spec, cp);
        if (!g) {
            has_prev = false;
            continue;
        }
        if (has_prev) pen_x += fonts_kern(spec, prev_cp, prev_gid, cp, g->gid);
        pen_x += (double) g->advance * adv_scale;
        prev_cp = cp;
        prev_gid = g->gid;
        has_prev = true;
    }

    return (unit) lround(pen_x);
}

size_t font_hit_test(struct font_spec spec, struct str s, unit x)
{
    if (x <= 0 || !s.len) return 0;

    struct font_metrics m = font_metrics(spec);
    double adv_scale = !fonts.test_mode ? fonts_advance_scale(spec) : 1.0;

    double pen_x = 0.0;
    uint32_t prev_cp = 0, prev_gid = 0;
    bool has_prev = false;

    const char *it = s.str;
    const char *end = s.str + s.len;
    while (it < end) {
        const char *char_start = it;
        uint32_t cp = font_utf8_next(&it, end);
        if (cp < 0x20) continue;

        double adv = 0.0;
        uint32_t gid = 0;
        if (fonts.test_mode) {
            if (has_prev) pen_x += fonts_kern(spec, prev_cp, 0, cp, 0);
            adv = fonts_test_advance(m, cp);
        }
        else {
            const struct font_glyph *g = fonts_glyph(spec, cp);
            if (!g) {
                has_prev = false;
                continue;
            }
            if (has_prev) pen_x += fonts_kern(spec, prev_cp, prev_gid, cp, g->gid);
            adv = (double) g->advance * adv_scale;
            gid = g->gid;
        }

        if ((double) x < pen_x + (adv * 0.5))
            return (size_t) (char_start - s.str);

        pen_x += adv;
        prev_cp = cp;
        prev_gid = gid;
        has_prev = true;
    }

    return s.len;
}

#undef ft_err
