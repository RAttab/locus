/* icons.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

static struct
{
    uint32_t tex;
} icons = {0};

static_assert(icon_bucket_len > 0);
static_assert(db_icons_atlas_w > 0 && db_icons_atlas_h > 0);


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static struct image icons_decode_atlas(void)
{
    struct image img = image_decode(db_icons_atlas, sizeof(db_icons_atlas));
    if (image_is_nil(img) || img.w != db_icons_atlas_w || img.h != db_icons_atlas_h) {
        failf("embedded icon atlas decode failed (%ux%u, expected %ux%u)",
                img.w, img.h, db_icons_atlas_w, db_icons_atlas_h);
    }
    return img;
}

static void icons_extract(
        enum icon_id id, enum icon_style style, struct image out[icon_bucket_len])
{
    assert(icon_valid(id));
    assert(icon_style_valid(style));

    locus_cleanup(image_free) struct image atlas = icons_decode_atlas();
    const struct icon_db_entry *e = &db_icons[id];

    for (size_t i = 0; i < icon_bucket_len; ++i) {
        uint16_t px = icon_buckets[i];
        struct icon_db_pos p = e->pos[style][i];
        assert((uint32_t) p.x + px <= atlas.w && (uint32_t) p.y + px <= atlas.h);

        out[i] = image_new(px, px);
        if (image_is_nil(out[i])) fail("icon extract alloc failed");

        for (uint32_t y = 0; y < px; ++y) {
            memcpy(image_at(&out[i], 0, y),
                    image_at(&atlas, p.x, p.y + y),
                    (size_t) px * sizeof(struct rgba));
        }
    }
}

static void icons_init(void)
{
    if (!engine_has_gl()) return;
    assert(!icons.tex);

    locus_cleanup(image_free) struct image img = icons_decode_atlas();

    icons.tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_clamp,
        .wrap_y = render_wrap_clamp,
        .filter = render_filter_linear,
        .no_mipmaps = true,
        .vram_cat = engine_vram_fonts_icons,
    });
}

static void icons_close(void)
{
    render_tex_free(icons.tex);
    icons = (typeof(icons)) {0};
}


// -----------------------------------------------------------------------------
// lookup
// -----------------------------------------------------------------------------

// Absorbs float32 scale / projection ULP overshoot so exact logical-to-physical
// bucket hits (e.g. 16 * 1.5f = 24) do not promote to the next size tier.
constexpr double icon_bucket_eps = 1e-6;

static size_t icons_bucket_idx_d(unit logical_px, double sx, double sy)
{
    if (logical_px <= 0) return 0;

    double s_max = locus_max(
            f64_is_pos(sx) ? sx : 1.0,
            f64_is_pos(sy) ? sy : 1.0);
    double need = (double) logical_px * s_max;

    for (size_t i = 0; i < icon_bucket_len; ++i) {
        if ((double) icon_buckets[i] >= need - icon_bucket_eps)
            return i;
    }
    return icon_bucket_len - 1;
}

static size_t icons_bucket_idx(unit logical_px, struct engine_scale scale)
{
    return icons_bucket_idx_d(
            logical_px,
            (double) f32_pos_or(scale.x, 1.0f),
            (double) f32_pos_or(scale.y, 1.0f));
}

static struct icon_sprite icons_sprite(enum icon_id id, enum icon_style style, size_t b_idx)
{
    assert(icon_valid(id));
    assert(icon_style_valid(style));
    assert(b_idx < icon_bucket_len);

    const struct icon_db_entry *e = &db_icons[id];
    uint16_t px = icon_buckets[b_idx];
    struct icon_db_pos p = e->pos[style][b_idx];

    float inv_w = 1.0f / (float) db_icons_atlas_w;
    float inv_h = 1.0f / (float) db_icons_atlas_h;

    return (struct icon_sprite) {
        .tex = icons.tex,
        .uv = make_uv(
                (float) p.x * inv_w,
                (float) p.y * inv_h,
                (float) (p.x + px) * inv_w,
                (float) (p.y + px) * inv_h),
        .px = px,
        .color = e->color,
    };
}

bool icon_is_color(enum icon_id id)
{
    return icon_valid(id) ? db_icons[id].color : false;
}

bool icon_has_style(enum icon_id id, enum icon_style style)
{
    if (!icon_valid(id) || !icon_style_valid(style)) return false;
    return style == icon_style_outline || db_icons[id].has_filled;
}

struct str icon_name(enum icon_id id)
{
    return icon_valid(id) ? db_icons[id].name : str_nil();
}

enum icon_id icon_find(struct str name)
{
    if (str_empty(name)) return icon_nil;

    for (enum icon_id id = 1; id < icon_len; ++id) {
        if (str_eq(icon_name(id), name))
            return id;
    }
    return icon_nil;
}

uint16_t icon_bucket_for(unit logical_px, struct engine_scale scale)
{
    return icon_buckets[icons_bucket_idx(logical_px, scale)];
}

struct icon_sprite icon_lookup(enum icon_id id, enum icon_style style, unit logical_px)
{
    if (!icon_valid(id) || !icon_style_valid(style)) return (struct icon_sprite) {0};
    return icons_sprite(id, style, icons_bucket_idx(logical_px, engine_scale()));
}
