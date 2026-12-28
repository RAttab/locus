/* palette.c
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// built-in curated color palettes (16 swatches each: 8 bases + 8 accents)
// -----------------------------------------------------------------------------

static constexpr struct rgba map_palette_tabletop_cols[] = {
    { 0xFF, 0xFF, 0xFF, 0xFF }, // Pure White
    { 0xF2, 0xE8, 0xD5, 0xFF }, // Warm Ivory
    { 0xD8, 0xC3, 0x9E, 0xFF }, // Parchment
    { 0x8E, 0x95, 0x9E, 0xFF }, // Stone Gray
    { 0x4C, 0x56, 0x6A, 0xFF }, // Slate
    { 0x23, 0x27, 0x30, 0xFF }, // Charcoal
    { 0x00, 0x00, 0x00, 0xFF }, // Black
    { 0x7A, 0x4E, 0x2D, 0xFF }, // Umber Wood

    { 0xD9, 0x48, 0x48, 0xFF }, // Crimson
    { 0xE0, 0x7A, 0x38, 0xFF }, // Rust Orange
    { 0xE5, 0xB8, 0x3B, 0xFF }, // Gold
    { 0x5B, 0x9A, 0x59, 0xFF }, // Moss Green
    { 0x2E, 0x8B, 0x7A, 0xFF }, // Forest Teal
    { 0x3B, 0x82, 0xC4, 0xFF }, // Cobalt Blue
    { 0x6B, 0x5B, 0xB8, 0xFF }, // Royal Indigo
    { 0xA8, 0x4B, 0x8C, 0xFF }, // Plum
};

static constexpr struct rgba map_palette_parchment_cols[] = {
    { 0xF7, 0xF0, 0xDF, 0xFF }, // Vellum
    { 0xEB, 0xDC, 0xBC, 0xFF }, // Light Parchment
    { 0xD4, 0xBC, 0x8E, 0xFF }, // Aged Paper
    { 0xB3, 0x94, 0x64, 0xFF }, // Sepia
    { 0x8C, 0x67, 0x42, 0xFF }, // Raw Umber
    { 0x5E, 0x40, 0x29, 0xFF }, // Walnut
    { 0x38, 0x26, 0x1A, 0xFF }, // Dark Espresso
    { 0x1D, 0x19, 0x16, 0xFF }, // Charcoal Ink

    { 0xA8, 0x33, 0x2C, 0xFF }, // Wax Seal Red
    { 0xC4, 0x68, 0x35, 0xFF }, // Terracotta
    { 0xC9, 0x9E, 0x3A, 0xFF }, // Antique Gold
    { 0x7B, 0x8A, 0x54, 0xFF }, // Olive Sage
    { 0x4C, 0x6E, 0x63, 0xFF }, // Patina Green
    { 0x49, 0x64, 0x7D, 0xFF }, // Faded Slate
    { 0x3A, 0x46, 0x6E, 0xFF }, // Indigo Ink
    { 0x78, 0x3F, 0x5B, 0xFF }, // Burgundy Plum
};

static constexpr struct rgba map_palette_dungeon_cols[] = {
    { 0xDC, 0xE0, 0xE6, 0xFF }, // Chalk
    { 0xB2, 0xB8, 0xC2, 0xFF }, // Pale Granite
    { 0x86, 0x8E, 0x9B, 0xFF }, // Flagstone
    { 0x5D, 0x65, 0x73, 0xFF }, // Ash Slate
    { 0x3E, 0x45, 0x52, 0xFF }, // Basalt
    { 0x28, 0x2D, 0x36, 0xFF }, // Deep Stone
    { 0x17, 0x1A, 0x21, 0xFF }, // Obsidian
    { 0x4A, 0x3A, 0x32, 0xFF }, // Worn Timber

    { 0xB8, 0x3A, 0x30, 0xFF }, // Blood Iron
    { 0xA8, 0x55, 0x2D, 0xFF }, // Iron Rust
    { 0xE0, 0x9F, 0x3E, 0xFF }, // Torch Amber
    { 0x6B, 0x7A, 0x45, 0xFF }, // Damp Moss
    { 0x3F, 0x7A, 0x6E, 0xFF }, // Verdigris
    { 0x30, 0x5A, 0x7A, 0xFF }, // Cistern Water
    { 0x5E, 0x4C, 0x8A, 0xFF }, // Shadow Violet
    { 0x96, 0xA8, 0xBA, 0xFF }, // Cold Steel
};

static constexpr struct rgba map_palette_forest_cols[] = {
    { 0xF0, 0xEB, 0xD8, 0xFF }, // Birch Bark
    { 0xD6, 0xC8, 0xA2, 0xFF }, // Sunlit Path
    { 0xB5, 0x96, 0x6E, 0xFF }, // Dry Clay
    { 0x8A, 0x63, 0x43, 0xFF }, // Cedar Wood
    { 0x5C, 0x40, 0x2B, 0xFF }, // Loam Soil
    { 0x3B, 0x29, 0x1C, 0xFF }, // Peat Earth
    { 0x6E, 0x75, 0x6F, 0xFF }, // River Stone
    { 0x26, 0x30, 0x29, 0xFF }, // Deep Canopy

    { 0xA8, 0xC2, 0x56, 0xFF }, // Sunlit Meadow
    { 0x6A, 0x9C, 0x4B, 0xFF }, // Fern Green
    { 0x3F, 0x70, 0x42, 0xFF }, // Pine Needle
    { 0x2B, 0x54, 0x3A, 0xFF }, // Deep Moss
    { 0x39, 0x82, 0x7E, 0xFF }, // Brook Teal
    { 0x4A, 0x7C, 0xA8, 0xFF }, // Sky Water
    { 0xD4, 0x87, 0x3B, 0xFF }, // Autumn Ochre
    { 0xC2, 0x4B, 0x42, 0xFF }, // Berry Red
};

static constexpr struct rgba map_palette_arcane_cols[] = {
    { 0xF0, 0xF2, 0xFF, 0xFF }, // Starlight
    { 0xC5, 0xCC, 0xE6, 0xFF }, // Moon Silver
    { 0x8E, 0x8A, 0xB8, 0xFF }, // Pale Lilac
    { 0x5A, 0x53, 0x82, 0xFF }, // Dusk Indigo
    { 0x36, 0x30, 0x59, 0xFF }, // Midnight
    { 0x1F, 0x1B, 0x36, 0xFF }, // Deep Cosmos
    { 0x11, 0x0F, 0x1C, 0xFF }, // Void Obsidian
    { 0xD9, 0xB8, 0x5B, 0xFF }, // Astral Gold

    { 0x38, 0xE4, 0xFF, 0xFF }, // Arcane Cyan
    { 0x4E, 0x8C, 0xFF, 0xFF }, // Aether Blue
    { 0x9B, 0x6B, 0xFF, 0xFF }, // Amethyst
    { 0xE6, 0x5C, 0xD6, 0xFF }, // Fey Magenta
    { 0xFF, 0x59, 0x83, 0xFF }, // Fey Rose
    { 0x3E, 0xE8, 0x8A, 0xFF }, // Eldritch Emerald
    { 0xA6, 0xF0, 0x38, 0xFF }, // Alchemical Lime
    { 0xFF, 0x7B, 0x42, 0xFF }, // Phoenix Ember
};

static constexpr struct rgba map_palette_desert_cols[] = {
    { 0xF5, 0xEB, 0xD4, 0xFF }, // Bleached Bone
    { 0xE8, 0xD1, 0xA2, 0xFF }, // Pale Sand
    { 0xD9, 0xB0, 0x6C, 0xFF }, // Desert Ochre
    { 0xC4, 0x8A, 0x4E, 0xFF }, // Sandstone
    { 0xA6, 0x63, 0x3C, 0xFF }, // Terracotta
    { 0x7D, 0x42, 0x2B, 0xFF }, // Canyon Clay
    { 0x4D, 0x2B, 0x1F, 0xFF }, // Burnt Umber
    { 0x29, 0x1E, 0x1C, 0xFF }, // Dusk Shadow

    { 0xD9, 0x53, 0x38, 0xFF }, // Sun Coral
    { 0xB0, 0x30, 0x2A, 0xFF }, // Spice Crimson
    { 0xE6, 0xB3, 0x3E, 0xFF }, // Sun Gold
    { 0x8C, 0x99, 0x52, 0xFF }, // Oasis Palm
    { 0x2E, 0x9C, 0x94, 0xFF }, // Oasis Turquoise
    { 0x34, 0x6B, 0x96, 0xFF }, // Cobalt Sky
    { 0x7A, 0x4B, 0x73, 0xFF }, // Desert Plum
    { 0x9C, 0x7A, 0x4C, 0xFF }, // Tarnished Bronze
};

static const struct map_palette_preset map_palette_preset_tbl[] = {
    {
        .id = map_palette_preset_tabletop,
        .key = str_lit("tabletop"),
        .label = str_lit("Tabletop Classics"),
        .colors = map_palette_tabletop_cols,
        .len = array_len(map_palette_tabletop_cols),
    },
    {
        .id = map_palette_preset_parchment,
        .key = str_lit("parchment"),
        .label = str_lit("Parchment & Ink"),
        .colors = map_palette_parchment_cols,
        .len = array_len(map_palette_parchment_cols),
    },
    {
        .id = map_palette_preset_dungeon,
        .key = str_lit("dungeon"),
        .label = str_lit("Dungeon Stone"),
        .colors = map_palette_dungeon_cols,
        .len = array_len(map_palette_dungeon_cols),
    },
    {
        .id = map_palette_preset_forest,
        .key = str_lit("forest"),
        .label = str_lit("Forest & Earth"),
        .colors = map_palette_forest_cols,
        .len = array_len(map_palette_forest_cols),
    },
    {
        .id = map_palette_preset_arcane,
        .key = str_lit("arcane"),
        .label = str_lit("Arcane & Fey"),
        .colors = map_palette_arcane_cols,
        .len = array_len(map_palette_arcane_cols),
    },
    {
        .id = map_palette_preset_desert,
        .key = str_lit("desert"),
        .label = str_lit("Desert & Sandstone"),
        .colors = map_palette_desert_cols,
        .len = array_len(map_palette_desert_cols),
    },
};

size_t map_palette_preset_count(void)
{
    return array_len(map_palette_preset_tbl);
}

const struct map_palette_preset *map_palette_preset_get(enum map_palette_preset_id id)
{
    for (size_t i = 0; i < array_len(map_palette_preset_tbl); ++i) {
        if (map_palette_preset_tbl[i].id == id) return &map_palette_preset_tbl[i];
    }
    return nullptr;
}

const struct map_palette_preset *map_palette_preset_at(size_t ix)
{
    return (ix < array_len(map_palette_preset_tbl)) ? &map_palette_preset_tbl[ix] : nullptr;
}

const struct map_palette_preset *map_palette_preset_find(struct str key)
{
    if (!key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_palette_preset_tbl); ++i) {
        if (str_eq_ci(map_palette_preset_tbl[i].key, key))
            return &map_palette_preset_tbl[i];
    }
    return nullptr;
}

const struct map_palette_preset *map_palette_preset_find_any(struct str name_or_key)
{
    if (!name_or_key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_palette_preset_tbl); ++i) {
        const struct map_palette_preset *p = &map_palette_preset_tbl[i];
        if (str_eq_ci(p->key, name_or_key) || str_eq_ci(p->label, name_or_key))
            return p;
    }
    return nullptr;
}

bool map_palette_is_builtin_name(struct str name)
{
    return map_palette_preset_find_any(name) != nullptr;
}


// -----------------------------------------------------------------------------
// palette value lifecycle
// -----------------------------------------------------------------------------

void map_palette_free(struct map_palette *p)
{
    if (!p) return;
    strbuf_free(&p->name);
    arr_free(&p->colors);
    *p = (struct map_palette) {0};
}

void map_palette_arr_free(map_palette_arr *a)
{
    if (!a) return;
    for (size_t i = 0; i < a->len; ++i)
        map_palette_free(&a->v[i]);
    arr_free(a);
}

struct map_palette map_palette_clone(const struct map_palette *src)
{
    assert(src);
    struct map_palette dst = {
        .name = strbuf_clone(&src->name),
        .builtin = src->builtin,
    };
    if (src->colors.len) arr_append(&dst.colors, src->colors.v, src->colors.len);
    return dst;
}

void map_palette_copy(struct map_palette *dst, const struct map_palette *src)
{
    assert(dst && src);
    if (dst == src) return;
    strbuf_set(&dst->name, strbuf_str(&src->name));
    arr_clear(&dst->colors);
    if (src->colors.len) arr_append(&dst->colors, src->colors.v, src->colors.len);
    dst->builtin = src->builtin;
}

struct map_palette map_palette_from_builtin(enum map_palette_preset_id id)
{
    const struct map_palette_preset *p = map_palette_preset_get(id);
    if (!p) p = map_palette_preset_get(map_palette_preset_default_id);
    assert(p);

    struct map_palette out = {
        .name = strbuf_from(p->label),
        .builtin = true,
    };
    arr_append(&out.colors, p->colors, p->len);
    return out;
}

struct map_palette map_palette_default(void)
{
    return map_palette_from_builtin(map_palette_preset_default_id);
}

bool map_palette_valid(const struct map_palette *p, bool require_name)
{
    if (!p) return false;
    struct str nm = strbuf_str(&p->name);
    if (require_name) {
        if (!map_valid_name(nm) || p->colors.len == 0) return false;
    }
    else if (!map_valid_opt_name(nm)) {
        return false;
    }
    return p->colors.len <= map_palette_max_colors;
}

bool map_palette_eq(const struct map_palette *a, const struct map_palette *b)
{
    assert(a && b);
    if (!str_eq(strbuf_str(&a->name), strbuf_str(&b->name)) ||
        a->colors.len != b->colors.len)
    {
        return false;
    }
    for (size_t i = 0; i < a->colors.len; ++i) {
        if (!rgba_eq(a->colors.v[i], b->colors.v[i])) return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// palette config CRUD
// -----------------------------------------------------------------------------

void map_palette_cfg_free(struct map_palette_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->default_name);
    map_palette_arr_free(&cfg->user);
    *cfg = (struct map_palette_cfg) {0};
}

void map_palette_cfg_copy(
        struct map_palette_cfg *dst, const struct map_palette_cfg *src)
{
    assert(dst && src);
    if (dst == src) return;

    map_palette_cfg_free(dst);
    strbuf_set(&dst->default_name, strbuf_str(&src->default_name));
    arr_reserve(&dst->user, src->user.len);
    for (size_t i = 0; i < src->user.len; ++i)
        arr_push(&dst->user, map_palette_clone(&src->user.v[i]));
}

void map_palette_cfg_default(struct map_palette_cfg *out)
{
    assert(out);
    map_palette_cfg_free(out);
}

struct map_palette *map_palette_cfg_find_user(
        struct map_palette_cfg *cfg, struct str name)
{
    return (struct map_palette *) map_palette_cfg_find_user_c(cfg, name);
}

const struct map_palette *map_palette_cfg_find_user_c(
        const struct map_palette_cfg *cfg, struct str name)
{
    if (!cfg || !name.len) return nullptr;
    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (str_eq_ci(strbuf_str(&cfg->user.v[i].name), name))
            return &cfg->user.v[i];
    }
    return nullptr;
}

struct map_palette map_palette_cfg_resolve_default(const struct map_palette_cfg *cfg)
{
    if (cfg && !strbuf_empty(&cfg->default_name)) {
        struct str def_name = strbuf_str(&cfg->default_name);
        const struct map_palette *u = map_palette_cfg_find_user_c(cfg, def_name);
        if (u) return map_palette_clone(u);

        const struct map_palette_preset *p = map_palette_preset_find_any(def_name);
        if (p) return map_palette_from_builtin(p->id);
    }
    return map_palette_default();
}

bool map_palette_cfg_upsert(
        struct map_palette_cfg *cfg, const struct map_palette *def)
{
    assert(cfg && def);
    if (!map_palette_valid(def, true)) return false;

    struct str name = str_trim(strbuf_str(&def->name));
    if (!map_valid_name(name) || map_palette_is_builtin_name(name))
        return false;

    struct map_palette copy = map_palette_clone(def);
    strbuf_set(&copy.name, name);
    copy.builtin = false;

    struct map_palette *existing = map_palette_cfg_find_user(cfg, name);
    if (existing) {
        map_palette_free(existing);
        *existing = copy;
        return true;
    }

    if (cfg->user.len >= map_max_user_palettes) {
        map_palette_free(&copy);
        return false;
    }
    arr_push(&cfg->user, copy);
    return true;
}

bool map_palette_cfg_remove(struct map_palette_cfg *cfg, struct str name)
{
    assert(cfg);
    if (!name.len) return false;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (!str_eq_ci(strbuf_str(&cfg->user.v[i].name), name)) continue;
        bool was_default = str_eq_ci(strbuf_str(&cfg->default_name), name);
        map_palette_free(&cfg->user.v[i]);
        arr_erase(&cfg->user, i);
        if (was_default) strbuf_clear(&cfg->default_name);
        return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// (color-palettes ...) codec
// -----------------------------------------------------------------------------

static bool map_palette_read_item(struct reader *in, struct map_palette *out)
{
    map_palette_free(out);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            if (!reader_str(in, &out->name) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("colors"))) {
            arr_clear(&out->colors);
            while (reader_more(in)) {
                struct rgba c = {0};
                if (!reader_rgba_compat(in, &c)) return false;
                if (out->colors.len >= map_palette_max_colors) {
                    reader_err(in, "color palette exceeds max swatches");
                    return false;
                }
                arr_push(&out->colors, c);
            }
            if (!reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    struct str trimmed = str_trim(strbuf_str(&out->name));
    if (!map_valid_name(trimmed) || map_palette_is_builtin_name(trimmed) ||
        out->colors.len == 0)
    {
        reader_err(in, "invalid color palette preset");
        return false;
    }
    strbuf_set(&out->name, trimmed);
    out->builtin = false;
    return true;
}

static bool map_palette_read_form(struct reader *in, struct map_palette_cfg *out)
{
    map_palette_cfg_default(out);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("default"))) {
            if (!map_preset_read_name(
                    in, "invalid default color palette name", &out->default_name))
                return false;
        }
        else if (str_eq(key, str_lit("palette"))) {
            if (out->user.len >= map_max_user_palettes) {
                reader_errf(in, "too many user color palettes (max %zu)",
                        map_max_user_palettes);
                return false;
            }
            locus_cleanup(map_palette_free) struct map_palette item = {0};
            if (!map_palette_read_item(in, &item)) return false;
            if (map_palette_cfg_find_user_c(out, strbuf_str(&item.name))) {
                reader_errf(in, "duplicate user color palette '%.*s'",
                        str_fmt_n(strbuf_str(&item.name), 64));
                return false;
            }
            if (!map_palette_cfg_upsert(out, &item)) {
                reader_err(in, "failed to add color palette preset");
                return false;
            }
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_palette_cfg_load_reader(
        struct reader *in, struct map_palette_cfg *out)
{
    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("color-palettes"))) {
            if (!map_palette_read_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_palette_cfg_default(out);
        return true;
    }

    map_palette_cfg_free(out);
    *out = parsed;
    parsed = (struct map_palette_cfg) {0};
    return true;
}

bool map_palette_cfg_load_mem(
        struct map_palette_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_palette_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_palette_cfg_load_reader(in, out)) {
        map_palette_cfg_default(out);
        return false;
    }
    return true;
}

bool map_palette_cfg_load(struct map_palette_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (config_open_file(&cfg, path, &in, &missing)) {
        if (missing) {
            map_palette_cfg_default(out);
            return true;
        }
        if (map_palette_cfg_load_reader(in, out)) return true;
    }
    map_palette_cfg_default(out);
    return false;
}

static bool map_palette_cfg_validate(const struct map_palette_cfg *cfg)
{
    if (!cfg) return false;
    if (cfg->user.len > map_max_user_palettes) {
        errf("too many user color palettes: %zu", cfg->user.len);
        return false;
    }
    if (!strbuf_empty(&cfg->default_name)) {
        struct str def_raw = strbuf_str(&cfg->default_name);
        if (!map_valid_name(def_raw) || !str_trim(def_raw).len) {
            err("invalid default color palette name");
            return false;
        }
    }
    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_palette *p = &cfg->user.v[i];
        if (!map_palette_valid(p, true)) return false;
        struct str ni = str_trim(strbuf_str(&p->name));
        if (!ni.len || map_palette_is_builtin_name(ni)) {
            err("invalid or colliding user color palette name");
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            struct str nj = str_trim(strbuf_str(&cfg->user.v[j].name));
            if (str_eq_ci(ni, nj)) {
                err("duplicate user color palette name");
                return false;
            }
        }
    }
    return true;
}

bool map_palette_cfg_save_mem(const struct map_palette_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);
    if (!map_palette_cfg_validate(cfg)) return false;

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    writer_open_form(w, "color-palettes");
    if (!strbuf_empty(&cfg->default_name))
        writer_field_str(w, "default", str_trim(strbuf_str(&cfg->default_name)));

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_palette *p = &cfg->user.v[i];

        writer_open_nl(w);
        writer_sym_cstr(w, "palette");
        writer_field_str(w, "name", str_trim(strbuf_str(&p->name)));
        writer_open_nl(w);
        writer_sym_cstr(w, "colors");
        for (size_t j = 0; j < p->colors.len; ++j)
            writer_rgba(w, p->colors.v[j]);
        writer_close(w);
        writer_close(w);
    }

    writer_close(w);
    return config_commit(&c);
}

bool map_palette_cfg_save(const struct map_palette_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_palette_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("color-palettes"), strbuf_str(&form_buf));
}


// -----------------------------------------------------------------------------
// map used-color collector
// -----------------------------------------------------------------------------

static void map_collect_push_color(size_t max_len, struct rgba c, map_rgba_arr *out)
{
    if (c.a == 0 || out->len >= max_len) return;
    for (size_t i = 0; i < out->len; ++i) {
        if (rgba_eq(out->v[i], c)) return;
    }
    arr_push(out, c);
}

static void map_collect_push_tint(size_t max_len, struct rgba c, map_rgba_arr *out)
{
    if (rgba_eq(c, rgba_white())) return;
    map_collect_push_color(max_len, c, out);
}

static void map_collect_level_colors(
        const struct map_level *lvl, size_t max_len, map_rgba_arr *out)
{
    map_collect_push_tint(max_len, lvl->bg.tint, out);

    for (size_t i = 0; i < lvl->objects.len; ++i) {
        const struct map_object *o = &lvl->objects.v[i];
        map_collect_push_color(max_len, o->custom_color, out);
        map_collect_push_tint(max_len, o->tint, out);
    }
    for (size_t i = 0; i < lvl->paths.len; ++i)
        map_collect_push_tint(max_len, lvl->paths.v[i].style.tint, out);
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall_style *ws = &lvl->walls.v[i].style;
        map_collect_push_tint(max_len, ws->tint, out);
        if (ws->light.mode == map_wall_light_translucent)
            map_collect_push_color(max_len, ws->light.tint, out);
    }
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->light.state == map_portal_window)
            map_collect_push_color(max_len, ptl->light.tint, out);
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        const struct map_text *t = &lvl->texts.v[i];
        map_collect_push_color(max_len, t->color, out);
        if (t->halo.enabled) map_collect_push_color(max_len, t->halo.color, out);
        if (t->box.enabled) {
            map_collect_push_color(max_len, t->box.fill, out);
            map_collect_push_color(max_len, t->box.border, out);
        }
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        for (size_t j = 0; j < a->ops.len; ++j) {
            const struct map_area_op *op = &a->ops.v[j];
            if (op->kind == map_area_op_floor) {
                map_collect_push_tint(max_len, op->floor.tint, out);
            }
            else if (op->kind == map_area_op_wall) {
                map_collect_push_tint(max_len, op->wall.tint, out);
                if (op->wall.light.mode == map_wall_light_translucent)
                    map_collect_push_color(max_len, op->wall.light.tint, out);
            }
            else if (op->kind == map_area_op_path) {
                map_collect_push_tint(max_len, op->path.tint, out);
            }
            else if (op->kind == map_area_op_scatter) {
                map_collect_push_color(max_len, op->scatter.custom_color, out);
                map_collect_push_tint(max_len, op->scatter.tint, out);
            }
        }
    }
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        map_collect_push_color(max_len, l->color.center, out);
        map_collect_push_color(max_len, l->color.edge, out);
    }
}

size_t map_collect_used_colors(
        const struct map *m, size_t max_len, map_rgba_arr *out)
{
    assert(m && out);
    size_t before = out->len;
    size_t cap = locus_min(max_len, map_palette_max_colors);
    for (size_t i = 0; i < m->levels.len && out->len < cap; ++i)
        map_collect_level_colors(&m->levels.v[i], cap, out);
    map_collect_push_color(cap, m->grid.color, out);
    return out->len - before;
}
