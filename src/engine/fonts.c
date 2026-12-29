/* fonts.c
   Remi Attab (remi.attab@gmail.com), 30 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// config & state
// -----------------------------------------------------------------------------

// Fixed GL_R8 2D glyph atlas dimensions (4 MiB VRAM; immutable UVs per frame).
constexpr uint16_t font_atlas_w = 2048;
constexpr uint16_t font_atlas_h = 2048;

// Texel border around each packed glyph to prevent GL_LINEAR edge bleed.
constexpr uint16_t font_atlas_pad = 1;

// Base pixel size for FT_RENDER_MODE_SDF glyphs. With FreeType's default 8 px
// SDF spread (font_sdf_spread), 48 px balances curve fidelity under zoom,
// atlas footprint (~64x64 px per glyph), and max halo reach (~16% of glyph h).
constexpr uint16_t font_sdf_px = 48;

// FreeType's default SDF spread radius in pixels (maps [-8, +8] px -> [0, 1]).
constexpr float font_sdf_spread = 8.0f;

// Max cached physical pixel dimension.
constexpr uint16_t font_cache_px_max = (1U << 12) - 1;

struct font_cache_px
{
    uint16_t x, y;
};

struct font_face_slot
{
    FT_Face face;
    struct font_cache_px px;
    uint8_t *owned;
};

struct font_glyph
{
    uint32_t gid;                        // FreeType glyph index (needed for FT_Get_Kerning)
    float advance;                       // Unscaled advance in FreeType px (physical px for raster, font_sdf_px for SDF)
    struct { int32_t x, y; } bearing;    // Signed offset from pen/baseline to bitmap top-left (px)
    struct { uint32_t w, h; } bmp;       // Rasterized bitmap size in atlas texels
    struct { float u0, v0, u1, v1; } uv; // Normalized top-down atlas UVs
};

static struct
{
    struct
    {
        bool init;
        FT_Library lib;
        arr(struct font_face_slot) faces;
    } ft;

    struct
    {
        GLuint tex;
        bool full;
        struct { uint16_t x, y, h; } shelf;
        arr(uint8_t) scratch;
    } atlas;

    struct
    {
        struct htable map;
        arr(struct font_glyph) list;
    } glyphs;
} fonts = {0};

static void fonts_sys_close(void);

// Converts a FreeType 26.6 fixed-point value (1/64 px units) to pixels.
static inline double ft_26_6_to_px(FT_Pos v)
{
    return (double) v / 64.0;
}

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

static constexpr uint8_t db_font_ui_regular[] = {
#embed "res/font/IbmPlexSansRegular.otf"
};

static constexpr uint8_t db_font_ui_bold[] = {
#embed "res/font/IbmPlexSansBold.otf"
};

static constexpr uint8_t db_font_ui_italic[] = {
#embed "res/font/IbmPlexSansItalic.otf"
};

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
    [font_face_ui]          = { db_font_ui_regular,   sizeof(db_font_ui_regular) },
    [font_face_ui_bold]     = { db_font_ui_bold,      sizeof(db_font_ui_bold) },
    [font_face_ui_italic]   = { db_font_ui_italic,    sizeof(db_font_ui_italic) },
    [font_face_mono]        = { db_font_mono_regular, sizeof(db_font_mono_regular) },
    [font_face_mono_bold]   = { db_font_mono_bold,    sizeof(db_font_mono_bold) },
    [font_face_mono_italic] = { db_font_mono_italic,  sizeof(db_font_mono_italic) },
};


// -----------------------------------------------------------------------------
// keys
// -----------------------------------------------------------------------------

// Hashes a glyph cache tuple into a non-zero 64-bit wyhash key (htable forbids 0).
static inline uint64_t font_glyph_key(
        enum font_face face, enum font_mode mode,
        struct font_cache_px cache_px, uint32_t cp)
{
    assert(face > font_face_nil && face < fonts.ft.faces.len);
    assert(mode <= font_mode_sdf);
    assert(cache_px.x >= 1 && cache_px.x <= font_cache_px_max);
    assert(cache_px.y >= 1 && cache_px.y <= font_cache_px_max);
    assert(cp <= 0x1FFFFFU);

    struct [[gnu::packed]]
    {
        uint16_t face;
        uint16_t px_x, px_y;
        uint8_t mode;
        uint32_t cp;
    } key_data = {
        .face = (uint16_t) face,
        .px_x = cache_px.x,
        .px_y = cache_px.y,
        .mode = (uint8_t) mode,
        .cp = cp,
    };

    hash_val h = hash_value(hash_init(), key_data);
    return h ? (uint64_t) h : 1ULL;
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

// Resolves the FreeType pixel dimensions used to rasterize and cache a glyph:
//   - SDF glyphs always cache once at font_sdf_px regardless of draw size.
//   - Raster glyphs cache at physical framebuffer pixel size (spec.px * scale)
//     so HiDPI displays get crisp hinted bitmaps.
static struct font_cache_px fonts_cache_px(struct font_spec spec)
{
    if (spec.mode == font_mode_sdf)
        return (struct font_cache_px) { .x = font_sdf_px, .y = font_sdf_px };

    struct engine_scale scale = fonts_scale();
    long px_x = lround((double) spec.px * (double) scale.x);
    long px_y = lround((double) spec.px * (double) scale.y);
    return (struct font_cache_px) {
        .x = (uint16_t) locus_bound(px_x, 1L, (long) font_cache_px_max),
        .y = (uint16_t) locus_bound(px_y, 1L, (long) font_cache_px_max),
    };
}

// Converts cached glyph horizontal metrics (stored in FreeType pixels) into
// logical DIP units at query/render time so runtime DPI changes stay accurate.
static double fonts_advance_scale(struct font_spec spec)
{
    if (spec.mode == font_mode_sdf)
        return (double) spec.px / (double) font_sdf_px;
    return 1.0 / (double) fonts_scale().x;
}

static void fonts_ensure_ft(void)
{
    if (fonts.ft.init) return;

    ft_err(FT_Init_FreeType(&fonts.ft.lib));
    arr_reserve(&fonts.ft.faces, font_face_len);
    arr_resize(&fonts.ft.faces, font_face_len);

    for (enum font_face f = 1; f < font_face_len; ++f) {
        const struct font_asset *asset = &fonts_assets[f];
        assert(asset->data && asset->len);

        FT_Open_Args args = {
            .flags = FT_OPEN_MEMORY,
            .memory_base = asset->data,
            .memory_size = (FT_Long) asset->len,
        };
        ft_err(FT_Open_Face(fonts.ft.lib, &args, 0, &fonts.ft.faces.v[f].face));
        assert(FT_IS_SCALABLE(fonts.ft.faces.v[f].face));
    }

    fonts.atlas.shelf.x = font_atlas_pad;
    fonts.atlas.shelf.y = font_atlas_pad;
    fonts.atlas.shelf.h = 0;
    arr_reserve(&fonts.glyphs.list, 128);
    fonts.ft.init = true;
}

// Lazily allocates the single shared GL_R8 2D glyph atlas, zero-cleared so
// 1 px glyph padding borders always sample 0 under GL_LINEAR filtering.
static void fonts_ensure_gl(void)
{
    if (!engine_has_gl() || fonts.atlas.tex) return;

    size_t sz = (size_t) font_atlas_w * (size_t) font_atlas_h;
    uint8_t *zeros = mem_array_alloc_t(*zeros, sz);

    glGenTextures(1, &fonts.atlas.tex);
    glBindTexture(GL_TEXTURE_2D, fonts.atlas.tex);
    // 1-byte GL_RED rows are not 4-byte aligned.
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

    perf_vram_add(engine_vram_fonts_icons, (uint64_t) font_atlas_w * (uint64_t) font_atlas_h);
    mem_free(zeros);
}

static GLuint fonts_tex(void)
{
    fonts_ensure_gl();
    return fonts.atlas.tex;
}

static void fonts_init(void)
{
    fonts_ensure_ft();
    fonts_ensure_gl();
}

static void fonts_close(void)
{
    fonts_sys_close();

    if (fonts.atlas.tex && engine_has_gl()) {
        glDeleteTextures(1, &fonts.atlas.tex);
        perf_vram_sub(engine_vram_fonts_icons, (uint64_t) font_atlas_w * (uint64_t) font_atlas_h);
    }

    htable_free(&fonts.glyphs.map);
    arr_free(&fonts.glyphs.list);
    arr_free(&fonts.atlas.scratch);

    for (size_t f = 1; f < fonts.ft.faces.len; ++f) {
        if (fonts.ft.faces.v[f].face) FT_Done_Face(fonts.ft.faces.v[f].face);
        mem_free(fonts.ft.faces.v[f].owned);
    }
    arr_free(&fonts.ft.faces);
    if (fonts.ft.lib) FT_Done_FreeType(fonts.ft.lib);

    fonts = (typeof(fonts)) {0};
}

static bool fonts_can_load(const char *label)
{
    fonts_ensure_ft();
    if (fonts.ft.faces.len >= UINT16_MAX) {
        errf("font face table full (%zu/%u) loading '%s'",
                fonts.ft.faces.len, (unsigned) UINT16_MAX, label);
        return false;
    }
    return true;
}

static enum font_face fonts_register_face(
        FT_Error err, FT_Face face, uint8_t *owned, const char *label)
{
    if (err) {
        errf("unable to load font '%s': %s (%d)",
                label, FT_Error_String(err) ?: "nil", err);
        if (face) FT_Done_Face(face);
        mem_free(owned);
        return font_face_nil;
    }
    if (!FT_IS_SCALABLE(face)) {
        errf("font '%s' is not scalable", label);
        FT_Done_Face(face);
        mem_free(owned);
        return font_face_nil;
    }

    size_t id = fonts.ft.faces.len;
    arr_push(&fonts.ft.faces, ((struct font_face_slot) {
        .face = face,
        .owned = owned,
    }));
    return (enum font_face) id;
}

enum font_face font_load_mem(const uint8_t *data, size_t len)
{
    if (!data || !len || len > (size_t) LONG_MAX) {
        errf("invalid font memory buffer: data=%p len=%zu", (const void *) data, len);
        return font_face_nil;
    }
    if (!fonts_can_load("<memory>")) return font_face_nil;

    uint8_t *copy = mem_array_alloc_t(*copy, len);
    memcpy(copy, data, len);

    FT_Open_Args args = {
        .flags = FT_OPEN_MEMORY,
        .memory_base = copy,
        .memory_size = (FT_Long) len,
    };
    FT_Face face = nullptr;
    FT_Error err = FT_Open_Face(fonts.ft.lib, &args, 0, &face);
    return fonts_register_face(err, face, copy, "<memory>");
}

enum font_face font_load_file(const char *path)
{
    if (!path || !*path) {
        err("invalid empty font path");
        return font_face_nil;
    }
    if (!fonts_can_load(path)) return font_face_nil;

    FT_Face face = nullptr;
    FT_Error err = FT_New_Face(fonts.ft.lib, path, 0, &face);
    return fonts_register_face(err, face, nullptr, path);
}

static void fonts_set_px(enum font_face face, struct font_cache_px cache_px)
{
    struct font_face_slot *slot = &fonts.ft.faces.v[face];
    if (slot->px.x == cache_px.x && slot->px.y == cache_px.y) return;
    ft_err(FT_Set_Pixel_Sizes(slot->face, cache_px.x, cache_px.y));
    slot->px = cache_px;
}

// Copies a FreeType grayscale bitmap into a tightly packed top-down scratch
// buffer and uploads it to (ax, ay) in the GL_R8 atlas. FreeType's pitch may
// exceed bmp->width (row padding) or be negative (bottom-up storage).
static void fonts_upload_glyph(uint16_t ax, uint16_t ay, const FT_Bitmap *bmp)
{
    if (!engine_has_gl() || !bmp->width || !bmp->rows) return;
    fonts_ensure_gl();

    size_t sz = (size_t) bmp->width * (size_t) bmp->rows;
    arr_reserve(&fonts.atlas.scratch, locus_max(sz, (size_t) 4096));

    // When pitch < 0, FreeType stores the bitmap bottom-up with buffer pointing
    // at the bottom row; start at the top row ((rows - 1) * |pitch| bytes ahead)
    // and step backward by negative pitch so row_src stays in-bounds on every row.
    const uint8_t *src_base = bmp->pitch >= 0
        ? bmp->buffer
        : bmp->buffer + (ptrdiff_t) (bmp->rows - 1) * (-(ptrdiff_t) bmp->pitch);
    for (uint32_t y = 0; y < bmp->rows; ++y) {
        const uint8_t *row_src = src_base + (ptrdiff_t) y * (ptrdiff_t) bmp->pitch;
        memcpy(fonts.atlas.scratch.v + ((size_t) y * bmp->width), row_src, bmp->width);
    }

    glBindTexture(GL_TEXTURE_2D, fonts.atlas.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(
            GL_TEXTURE_2D, 0,
            (GLint) ax, (GLint) ay, (GLsizei) bmp->width, (GLsizei) bmp->rows,
            GL_RED, GL_UNSIGNED_BYTE, fonts.atlas.scratch.v);
    glBindTexture(GL_TEXTURE_2D, 0);
}

static bool fonts_pack_glyph_atlas(
        uint32_t cp, const FT_Bitmap *bmp, struct font_glyph *entry)
{
    assert(bmp->pixel_mode == FT_PIXEL_MODE_GRAY);
    uint32_t bw = bmp->width;
    uint32_t bh = bmp->rows;

    if (bw + (2U * font_atlas_pad) > font_atlas_w
            || bh + (2U * font_atlas_pad) > font_atlas_h)
    {
        errf("font glyph U+%04X (%ux%u) exceeds atlas (%ux%u)",
                cp, bw, bh, font_atlas_w, font_atlas_h);
        return false;
    }

    // Compute candidate shelf position before mutating fonts.atlas.shelf
    // so an overflow never corrupts the active shelf or caches a blank glyph.
    uint32_t sx = fonts.atlas.shelf.x;
    uint32_t sy = fonts.atlas.shelf.y;
    uint32_t sh = fonts.atlas.shelf.h;
    if (sx + bw + font_atlas_pad > font_atlas_w) {
        sx = font_atlas_pad;
        sy += sh + font_atlas_pad;
        sh = 0;
    }

    if (sy + bh + font_atlas_pad > font_atlas_h) {
        if (!fonts.atlas.full) {
            fonts.atlas.full = true;
            errf("font atlas (%ux%u) full", font_atlas_w, font_atlas_h);
        }
        return false;
    }

    fonts.atlas.shelf.x = (uint16_t) (sx + bw + font_atlas_pad);
    fonts.atlas.shelf.y = (uint16_t) sy;
    fonts.atlas.shelf.h = locus_max((uint16_t) sh, (uint16_t) bh);

    fonts_upload_glyph((uint16_t) sx, (uint16_t) sy, bmp);

    entry->bmp.w = bw;
    entry->bmp.h = bh;
    entry->uv.u0 = (float) sx / (float) font_atlas_w;
    entry->uv.v0 = (float) sy / (float) font_atlas_h;
    entry->uv.u1 = (float) (sx + bw) / (float) font_atlas_w;
    entry->uv.v1 = (float) (sy + bh) / (float) font_atlas_h;
    return true;
}

static const struct font_glyph *fonts_glyph(struct font_spec spec, uint32_t cp)
{
    assert(spec.face > font_face_nil);
    assert(spec.px > 0);
    fonts_ensure_ft();
    assert(spec.face < fonts.ft.faces.len);

    struct font_cache_px cache_px = fonts_cache_px(spec);
    uint64_t key = font_glyph_key(spec.face, spec.mode, cache_px, cp);
    struct htable_ret cached = htable_get(&fonts.glyphs.map, key);
    if (cached.ok) return arr_at(&fonts.glyphs.list, cached.value);

    FT_Face face = fonts.ft.faces.v[spec.face].face;
    fonts_set_px(spec.face, cache_px);

    FT_UInt gid = FT_Get_Char_Index(face, cp);
    if (gid == 0) {
        uint64_t notdef_key = font_glyph_key(spec.face, spec.mode, cache_px, 0);
        if (notdef_key != key) {
            struct htable_ret notdef = htable_get(&fonts.glyphs.map, notdef_key);
            if (notdef.ok) return arr_at(&fonts.glyphs.list, notdef.value);
            key = notdef_key;
        }
    }
    FT_Int32 load_flags = (spec.mode == font_mode_sdf)
        ? (FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) : FT_LOAD_NO_BITMAP;
    ft_err(FT_Load_Glyph(face, gid, load_flags));
    FT_GlyphSlot slot = face->glyph;

    if (spec.mode == font_mode_sdf) {
        // Always rasterize via FT_RENDER_MODE_NORMAL first, then run FreeType's
        // bitmap-to-SDF (bsdf) pass. FreeType's direct outline-to-SDF renderer
        // produces interior sign inversions on overlapping TrueType/VF contours
        // (e.g. Roboto, Adwaita, Cantarell), whereas NORMAL -> SDF preserves
        // subpixel AA edges with zero contour-overlap artifacts.
        ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL));
        ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_SDF));
    }
    else {
        ft_err(FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL));
    }

    FT_Bitmap *bmp = &slot->bitmap;
    struct font_glyph entry = {
        .gid = gid,
        .bearing = { .x = slot->bitmap_left, .y = slot->bitmap_top },
        .advance = (float) ft_26_6_to_px(slot->advance.x),
    };

    if (bmp->width > 0 && bmp->rows > 0 && !fonts_pack_glyph_atlas(cp, bmp, &entry))
        return nullptr;

    size_t idx = fonts.glyphs.list.len;
    const struct font_glyph *out = arr_push(&fonts.glyphs.list, entry);
    struct htable_ret put_ret = htable_put(&fonts.glyphs.map, key, idx);
    assert(put_ret.ok);

    return out;
}

static double fonts_kern(struct font_spec spec, uint32_t prev_gid, uint32_t gid)
{
    if (!prev_gid || !gid) return 0.0;

    FT_Face face = fonts.ft.faces.v[spec.face].face;
    if (!FT_HAS_KERNING(face)) return 0.0;

    fonts_set_px(spec.face, fonts_cache_px(spec));

    FT_Vector delta = {0};
    ft_err(FT_Get_Kerning(face, prev_gid, gid, FT_KERNING_DEFAULT, &delta));
    return ft_26_6_to_px(delta.x) * fonts_advance_scale(spec);
}


// -----------------------------------------------------------------------------
// metrics, measure, cursor, & hit test
// -----------------------------------------------------------------------------

struct font_metrics font_metrics(struct font_spec spec)
{
    assert(spec.face > font_face_nil);
    assert(spec.px > 0);
    fonts_ensure_ft();
    assert(spec.face < fonts.ft.faces.len);

    struct font_cache_px cache_px = fonts_cache_px(spec);
    fonts_set_px(spec.face, cache_px);

    FT_Face face = fonts.ft.faces.v[spec.face].face;
    double y_scale = spec.mode == font_mode_raster
        ? (1.0 / (double) fonts_scale().y)
        : ((double) spec.px / (double) font_sdf_px);

    // FreeType's descender is negative (below baseline); negate for positive DIP height.
    double phys_asc = ft_26_6_to_px(face->size->metrics.ascender);
    double phys_desc = ft_26_6_to_px(-face->size->metrics.descender);
    double phys_h = ft_26_6_to_px(face->size->metrics.height);
    if (phys_desc < 0.0) phys_desc = 0.0;

    unit ascent = locus_max((unit) 1, (unit) lround(phys_asc * y_scale));
    unit descent = locus_max((unit) 0, (unit) lround(phys_desc * y_scale));
    unit line_h = locus_max(ascent + descent, (unit) lround(phys_h * y_scale));

    double adv_scale = fonts_advance_scale(spec);
    // Query ' ' for natural word-spacing gaps and '0' for CSS-like 1ch tabular
    // digit width (used by fixed-capacity inputs, numeric readouts, & scroll steps).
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

// Shared pen state for UTF-8 glyph lookup, kerning, and line stepping
// across font_measure(), font_cursor*(), font_hit_test*(), and render_text().
struct font_pen
{
    struct font_spec spec;
    struct font_metrics metrics;
    double adv_scale;
    double x;
    unit y;
    uint32_t prev_gid;
    bool has_prev;
};

static struct font_pen font_pen_init(struct font_spec spec)
{
    struct font_metrics m = font_metrics(spec);
    return (struct font_pen) {
        .spec = spec,
        .metrics = m,
        .adv_scale = fonts_advance_scale(spec),
    };
}

// Resolves the glyph for cp, applies kerning against the previous glyph onto
// pen->x, and returns the glyph's logical advance in *out_adv without advancing
// pen->x yet (callers draw/hit-test at pen->x, then add *out_adv).
static const struct font_glyph *font_pen_step(
        struct font_pen *pen, uint32_t cp, double *out_adv)
{
    const struct font_glyph *g = fonts_glyph(pen->spec, cp);
    if (!g) {
        pen->has_prev = false;
        return nullptr;
    }

    if (pen->has_prev) pen->x += fonts_kern(pen->spec, pen->prev_gid, g->gid);
    *out_adv = (double) g->advance * pen->adv_scale;
    pen->prev_gid = g->gid;
    pen->has_prev = true;
    return g;
}

static void font_pen_advance(struct font_pen *pen, uint32_t cp)
{
    double adv = 0.0;
    if (font_pen_step(pen, cp, &adv)) pen->x += adv;
}

static inline double font_align_offset(
        enum font_align align, double box_w, double line_w)
{
    switch (align)
    {
    case font_align_center: { return 0.5 * (box_w - line_w); }
    case font_align_right:  { return box_w - line_w; }
    default:                { return 0.0; }
    }
}

static double font_line_width(
        struct font_spec spec, double adv_scale, struct str line)
{
    struct font_pen pen = { .spec = spec, .adv_scale = adv_scale };
    const char *it = line.str;
    const char *end = line.str + line.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (!str_is_ctrl(cp)) font_pen_advance(&pen, cp);
    }
    return pen.x;
}

static void font_box_size(
        struct font_spec spec,
        struct font_metrics m,
        double adv_scale,
        struct str s,
        double *out_w,
        double *out_h)
{
    if (!s.len) {
        if (out_w) *out_w = 0.0;
        if (out_h) *out_h = (double) m.line_h;
        return;
    }

    double max_w = 0.0;
    size_t lines = 0;
    const char *line_start = s.str;
    const char *end = s.str + s.len;

    for (;;) {
        const char *nl = memchr(line_start, '\n', (size_t) (end - line_start));
        const char *line_end = nl ? nl : end;
        double lw = font_line_width(
                spec, adv_scale, make_str(line_start, (size_t) (line_end - line_start)));
        max_w = locus_max(max_w, lw);
        lines++;
        if (!nl) break;
        line_start = nl + 1;
    }

    if (out_w) *out_w = max_w;
    if (out_h) *out_h = (double) ((unit) lines * m.line_h);
}

struct dim font_measure(struct font_spec spec, struct str s)
{
    struct font_metrics m = font_metrics(spec);
    double w = 0.0, h = 0.0;
    font_box_size(spec, m, fonts_advance_scale(spec), s, &w, &h);
    return make_dim((unit) lround(w), (unit) lround(h));
}

struct pos font_cursor_aligned(
        struct font_spec spec, struct str s, size_t byte_off, enum font_align align)
{
    if (!s.len) return make_pos(0, 0);

    struct font_pen pen = font_pen_init(spec);
    size_t clamped = locus_min(byte_off, s.len);
    if (!clamped && align == font_align_left) return make_pos(0, 0);

    double box_w = 0.0;
    if (align != font_align_left && s.len)
        font_box_size(spec, pen.metrics, pen.adv_scale, s, &box_w, nullptr);

    const char *target = s.str + clamped;
    const char *end = s.str + s.len;
    const char *line_start = s.str;

    for (;;) {
        const char *nl = line_start < end
            ? memchr(line_start, '\n', (size_t) (end - line_start))
            : nullptr;
        const char *line_end = nl ? nl : end;

        if (target > line_end) {
            pen.y += pen.metrics.line_h;
            line_start = nl + 1;
            continue;
        }

        if (align != font_align_left) {
            struct str line = make_str(line_start, (size_t) (line_end - line_start));
            pen.x = font_align_offset(align, box_w, font_line_width(spec, pen.adv_scale, line));
        }

        const char *it = line_start;
        while (it < target) {
            const char *next = it;
            uint32_t cp = str_utf8_decode(&next, line_end);
            // If byte_off lands mid-codepoint, stop before that incomplete glyph.
            if (next > target) break;
            it = next;
            if (!str_is_ctrl(cp)) font_pen_advance(&pen, cp);
        }
        return make_pos((unit) lround(pen.x), pen.y);
    }
}

struct pos font_cursor(struct font_spec spec, struct str s, size_t byte_off)
{
    return font_cursor_aligned(spec, s, byte_off, font_align_left);
}

size_t font_hit_test_aligned(
        struct font_spec spec, struct str s, struct pos pos, enum font_align align)
{
    struct font_pen pen = font_pen_init(spec);
    if (!s.len || pos.y < 0) return 0;

    size_t target_line = (size_t) (pos.y / pen.metrics.line_h);
    size_t line = 0;
    const char *line_start = s.str;
    const char *end = s.str + s.len;

    while (line < target_line) {
        const char *nl = line_start < end
            ? memchr(line_start, '\n', (size_t) (end - line_start))
            : nullptr;
        if (!nl) return s.len;
        line_start = nl + 1;
        line++;
    }

    const char *nl = line_start < end
        ? memchr(line_start, '\n', (size_t) (end - line_start))
        : nullptr;
    const char *line_end = nl ? nl : end;

    double line_x = 0.0;
    if (align != font_align_left) {
        double box_w = 0.0;
        font_box_size(spec, pen.metrics, pen.adv_scale, s, &box_w, nullptr);
        struct str line_s = make_str(line_start, (size_t) (line_end - line_start));
        line_x = font_align_offset(align, box_w, font_line_width(spec, pen.adv_scale, line_s));
    }

    if ((double) pos.x <= line_x) return (size_t) (line_start - s.str);

    pen.x = line_x;
    const char *it = line_start;
    while (it < line_end) {
        const char *char_start = it;
        uint32_t cp = str_utf8_decode(&it, line_end);
        if (str_is_ctrl(cp)) continue;

        double adv = 0.0;
        if (!font_pen_step(&pen, cp, &adv)) continue;

        // Snap clicks on the left half of a glyph before it, right half after.
        if ((double) pos.x < pen.x + (adv * 0.5))
            return (size_t) (char_start - s.str);

        pen.x += adv;
    }

    return (size_t) (line_end - s.str);
}

size_t font_hit_test(struct font_spec spec, struct str s, struct pos pos)
{
    return font_hit_test_aligned(spec, s, pos, font_align_left);
}

#undef ft_err
