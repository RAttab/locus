/* fonts.c
   Remi Attab (remi.attab@gmail.com), 30 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr char fonts_map_first = 33;
constexpr char fonts_map_last = 127;
constexpr size_t fonts_map_len = (fonts_map_last - fonts_map_first) + 1;

struct font_glyph { unit w, h, baseline; };
struct { GLuint id; struct font_glyph glyph; } fonts[font_len];

static GLuint font_id(enum render_font font)
{
    assert(font && font < font_len);

    GLuint id = fonts[font].id;
    assert(id);

    return id;
}

static struct font_glyph font_glyph(enum render_font font)
{
    assert(font && font < font_len);
    return fonts[font].glyph;
}

static float fonts_depth(char c)
{
    return likely(c >= fonts_map_first && c < fonts_map_last) ?
        (c - fonts_map_first + 1) : 0.0f;
}


// -----------------------------------------------------------------------------
// db
// -----------------------------------------------------------------------------

struct font
{
    const char *name;

    const void *data;
    size_t len;

    uint32_t pt;
    unit tex_w, tex_h;
    struct font_glyph glyph;
    uint32_t *texels;
};

static constexpr uint8_t db_font_regular[] = {
#embed "res/font/IbmPlexMonoRegular.otf"
};

static constexpr uint8_t db_font_bold[] = {
#embed "res/font/IbmPlexMonoBold.otf"
};

static constexpr uint8_t db_font_italic[] = {
#embed "res/font/IbmPlexMonoItalic.otf"
};

static struct font fonts_db(enum render_font id)
{
    switch (id)
    {

    case font_base: {
        return (struct font) {
            .name = "base",
            .data = db_font_regular,
            .len = sizeof(db_font_regular),
        };
    }

    case font_bold: {
        return (struct font) {
            .name = "bold",
            .data = db_font_bold,
            .len = sizeof(db_font_bold),
        };
    }

    case font_italic: {
        return (struct font) {
            .name = "italic",
            .data = db_font_italic,
            .len = sizeof(db_font_italic),
        };
    }

    default: { assert(false); }
    }
}


// -----------------------------------------------------------------------------
// populate
// -----------------------------------------------------------------------------

#include <ft2build.h>
#include FT_FREETYPE_H

static FT_Library ft_library;

#define ft_err(p)                                                       \
    ({                                                                  \
        typeof(p) err = (p);                                            \
        if (unlikely(err)) {                                            \
            fprintf(stderr, "ft-error<%s, %u> %s: %s (%d)\n",           \
                    __FILE__, __LINE__, #p, FT_Error_String(err), err); \
            abort();                                                    \
        }                                                               \
        err;                                                            \
    })

constexpr float fonts_base_px = 14.0f;

static void fonts_freetype(struct font *font)
{
    FT_Open_Args args = {
        .flags = FT_OPEN_MEMORY,
        .memory_base = font->data,
        .memory_size = font->len,
    };

    FT_Face face;
    ft_err(FT_Open_Face(ft_library, &args, 0, &face));
    assert(FT_IS_SCALABLE(face));

    struct engine_scale scale = engine_scale();
    if (scale.x <= 0.0f) scale.x = 1.0f;
    if (scale.y <= 0.0f) scale.y = 1.0f;

    const uint32_t pt = (uint32_t) lround((double) fonts_base_px * 64.0 * (double) scale.y);
    ft_err(FT_Set_Char_Size(face, 0, pt, 72, 72));

    int64_t width = 0;
    int64_t ascender = 0;
    int64_t descender = 0;
    for (size_t i = 0; i < fonts_map_len; ++i) {
        ft_err(FT_Load_Char(face, fonts_map_first + i, FT_LOAD_RENDER));
        FT_Glyph_Metrics *metrics = &face->glyph->metrics;
        width = locus_max(width, metrics->width);
        ascender = locus_max(ascender, metrics->horiBearingY);
        descender = locus_max(descender, metrics->height - metrics->horiBearingY);
    }

    const unit tex_w = i64_ceil_div(width, 64);
    const unit tex_h = i64_ceil_div(ascender + descender, 64);
    const unit tex_base = i64_ceil_div(ascender, 64);

    const size_t glyph_len = (size_t) tex_w * (size_t) tex_h;
    uint32_t *texels = mem_array_alloc_t(*texels, glyph_len * fonts_map_len);

    // First glyph is blank to deal with all the non-printable characters.
    for (size_t i = 1; i < fonts_map_len; ++i) {
        ft_err(FT_Load_Char(face, fonts_map_first + i - 1, FT_LOAD_RENDER));
        FT_GlyphSlot slot = face->glyph;

        FT_Bitmap *ft_bitmap = &slot->bitmap;
        assert(ft_bitmap->pitch == (int) ft_bitmap->width);
        assert(ft_bitmap->pixel_mode == FT_PIXEL_MODE_GRAY);
        assert(ft_bitmap->num_grays == 256);

        uint32_t *out = texels + (glyph_len * i);
        for (size_t y = 0; y < ft_bitmap->rows; ++y) {
            for (size_t x = 0; x < ft_bitmap->width; ++x) {
                ssize_t col = (ssize_t) x + slot->bitmap_left;
                ssize_t row = (ssize_t) tex_base - slot->bitmap_top + (ssize_t) y;
                if (col < 0 || col >= tex_w || row < 0 || row >= tex_h) continue;

                uint8_t in = ft_bitmap->buffer[y * ft_bitmap->width + x];
                out[(size_t) row * (size_t) tex_w + (size_t) col] = 0xFFFFFF00U | in;
            }
        }
    }

    FT_Done_Face(face);

    font->pt = pt;
    font->tex_w = tex_w;
    font->tex_h = tex_h;
    font->glyph = (struct font_glyph) {
        .w = locus_max((unit) 1, (unit) lround((double) tex_w / (double) scale.x)),
        .h = locus_max((unit) 1, (unit) lround((double) tex_h / (double) scale.y)),
        .baseline = locus_max((unit) 1, (unit) lround((double) tex_base / (double) scale.y)),
    };
    font->texels = texels;
}

static void fonts_load(enum render_font type)
{
    struct font font = fonts_db(type);
    fonts_freetype(&font);

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D_ARRAY, id);

    glTexImage3D(
            GL_TEXTURE_2D_ARRAY, 0,
            GL_RGBA, font.tex_w, font.tex_h, fonts_map_len, 0,
            GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, font.texels);
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    mem_free(font.texels);

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    fonts[type].id = id;
    fonts[type].glyph = font.glyph;
}

static struct font_glyph fonts_init(void)
{
    ft_err(FT_Init_FreeType(&ft_library));

    for (enum render_font id = 1; id < font_len; ++id)
        fonts_load(id);

    return fonts[font_base].glyph;
}

static void fonts_close(void)
{
    for (enum render_font id = 1; id < font_len; ++id)
        glDeleteTextures(1, &fonts[id].id);

    if (ft_library) {
        FT_Done_FreeType(ft_library);
        ft_library = nullptr;
    }
}

static void fonts_test_init(struct font_glyph glyph)
{
    for (enum render_font id = 1; id < font_len; ++id)
        fonts[id].glyph = glyph;
}

static void fonts_test_close(void)
{
    memset(fonts, 0, sizeof(fonts));
}

#undef ft_err
