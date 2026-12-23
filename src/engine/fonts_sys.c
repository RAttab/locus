/* fonts_sys.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

struct font_sys_style
{
    struct strbuf name;
    struct strbuf path;
    enum font_face face;
    bool bold, italic, embedded, load_failed;
};

struct font_sys_family
{
    struct strbuf name;
    arr(struct font_sys_style) styles;
    bool embedded;
};

static struct
{
    bool scanned;
    bool custom_dirs;
    strbuf_arr dirs;
    arr(struct font_sys_family) families;
} fonts_sys = {0};

struct font_sys_scan_ctx
{
    struct htable family_map;
    struct strbuf path_buf;
};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void fonts_sys_clear_families(void)
{
    for (size_t i = 0; i < fonts_sys.families.len; ++i) {
        struct font_sys_family *fam = &fonts_sys.families.v[i];
        strbuf_free(&fam->name);
        for (size_t j = 0; j < fam->styles.len; ++j) {
            strbuf_free(&fam->styles.v[j].name);
            strbuf_free(&fam->styles.v[j].path);
        }
        arr_free(&fam->styles);
    }
    arr_free(&fonts_sys.families);
    fonts_sys.scanned = false;
}

static void fonts_sys_close(void)
{
    fonts_sys_clear_families();
    strbuf_arr_free(&fonts_sys.dirs);
    fonts_sys = (typeof(fonts_sys)) {0};
}

static size_t font_sys_find_family(
        const struct htable *map, struct str name)
{
    if (map) {
        struct htable_ret r = htable_get(map, str_hash_key_ci(name));
        if (!r.ok) return fonts_sys.families.len;
        size_t ix = (size_t) r.value;
        if (ix < fonts_sys.families.len
                && str_eq_ci(strbuf_str(&fonts_sys.families.v[ix].name), name))
        {
            return ix;
        }
    }

    for (size_t i = 0; i < fonts_sys.families.len; ++i) {
        if (str_eq_ci(strbuf_str(&fonts_sys.families.v[i].name), name))
            return i;
    }
    return fonts_sys.families.len;
}

static void font_sys_record(
        struct font_sys_scan_ctx *ctx,
        struct str family,
        struct str style_name,
        struct str path,
        enum font_face face,
        bool bold,
        bool italic,
        bool embedded)
{
    if (!family.len) return;
    if (!style_name.len) style_name = str_lit("Regular");

    size_t fam_ix = font_sys_find_family(&ctx->family_map, family);
    if (fam_ix == fonts_sys.families.len) {
        struct font_sys_family *fam = arr_add(&fonts_sys.families);
        strbuf_set(&fam->name, family);
        fam->embedded = embedded;
        (void) htable_put(&ctx->family_map, str_hash_key_ci(family), fam_ix);
    }

    struct font_sys_family *fam = &fonts_sys.families.v[fam_ix];
    for (size_t i = 0; i < fam->styles.len; ++i) {
        if (str_eq_ci(strbuf_str(&fam->styles.v[i].name), style_name))
            return;
    }

    struct font_sys_style *st = arr_add(&fam->styles);
    strbuf_set(&st->name, style_name);
    if (path.len) strbuf_set(&st->path, path);
    st->face = face;
    st->bold = bold;
    st->italic = italic;
    st->embedded = embedded;
}

static enum dir_walk_ctrl font_sys_walk_cb(
        const struct dir_walk_entry *entry, void *raw_ctx)
{
    if (!entry->info.is_file) return dir_walk_continue;
    if (!path_has_ext(entry->path, str_lit(".ttf"))
            && !path_has_ext(entry->path, str_lit(".otf")))
    {
        return dir_walk_continue;
    }

    struct font_sys_scan_ctx *ctx = raw_ctx;
    strbuf_set(&ctx->path_buf, entry->path);

    FT_Face face = nullptr;
    if (FT_New_Face(fonts.ft.lib, strbuf_cstr(&ctx->path_buf), 0, &face))
        return dir_walk_continue;

    if (FT_IS_SCALABLE(face) && face->family_name && face->family_name[0]) {
        struct str family = make_str_cstr(face->family_name);
        struct str style_name = (face->style_name && face->style_name[0])
            ? make_str_cstr(face->style_name)
            : str_lit("Regular");
        bool bold = (face->style_flags & FT_STYLE_FLAG_BOLD) != 0;
        bool italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;

        font_sys_record(
                ctx, family, style_name, entry->path,
                font_face_nil, bold, italic, false);
    }

    FT_Done_Face(face);
    return dir_walk_continue;
}

static int font_sys_style_rank(struct str name)
{
    if (str_eq_ci(name, str_lit("Regular"))) return 0;
    if (str_eq_ci(name, str_lit("Bold"))) return 1;
    if (str_eq_ci(name, str_lit("Italic"))) return 2;
    if (str_eq_ci(name, str_lit("Bold Italic"))) return 3;
    return 4;
}

static int font_sys_style_cmp(const void *pa, const void *pb)
{
    const struct font_sys_style *a = pa;
    const struct font_sys_style *b = pb;
    struct str sa = strbuf_str(&a->name);
    struct str sb = strbuf_str(&b->name);
    int ra = font_sys_style_rank(sa);
    int rb = font_sys_style_rank(sb);
    if (ra != rb) return (ra < rb) ? -1 : 1;
    return str_cmp_ci_tie(sa, sb);
}

static int font_sys_family_cmp(const void *pa, const void *pb)
{
    const struct font_sys_family *a = pa;
    const struct font_sys_family *b = pb;
    return str_cmp_ci_tie(strbuf_str(&a->name), strbuf_str(&b->name));
}

static void font_sys_seed_embedded(struct font_sys_scan_ctx *ctx)
{
    static const struct
    {
        struct str family, style;
        enum font_face face;
        bool bold, italic;
    } embedded[] = {
        { str_lit("IBM Plex Sans"), str_lit("Regular"), font_face_ui,          false, false },
        { str_lit("IBM Plex Sans"), str_lit("Bold"),    font_face_ui_bold,     true,  false },
        { str_lit("IBM Plex Sans"), str_lit("Italic"),  font_face_ui_italic,   false, true  },
        { str_lit("IBM Plex Mono"), str_lit("Regular"), font_face_mono,        false, false },
        { str_lit("IBM Plex Mono"), str_lit("Bold"),    font_face_mono_bold,   true,  false },
        { str_lit("IBM Plex Mono"), str_lit("Italic"),  font_face_mono_italic, false, true  },
    };

    for (size_t i = 0; i < array_len(embedded); ++i) {
        font_sys_record(
                ctx, embedded[i].family, embedded[i].style, str_nil(),
                embedded[i].face, embedded[i].bold, embedded[i].italic, true);
    }
}

static void font_sys_scan_dir(struct font_sys_scan_ctx *ctx, struct str dir)
{
    if (!dir.len || !path_is_dir(dir)) return;
    (void) dir_walk(
            dir,
            (struct dir_walk_opts) { .follow_symlinks = true },
            font_sys_walk_cb,
            ctx);
}

static void font_sys_scan_defaults(struct font_sys_scan_ctx *ctx)
{
    static const struct str home_dirs[] = {
        str_lit("~/.local/share/fonts"),
        str_lit("~/.fonts"),
    };
    static const struct str sys_dirs[] = {
        str_lit("/usr/local/share/fonts"),
        str_lit("/usr/share/fonts"),
    };

    locus_cleanup(strbuf_free) struct strbuf expanded = {0};
    for (size_t i = 0; i < array_len(home_dirs); ++i) {
        if (path_expand_home(&expanded, home_dirs[i]))
            font_sys_scan_dir(ctx, strbuf_str(&expanded));
    }
    for (size_t i = 0; i < array_len(sys_dirs); ++i)
        font_sys_scan_dir(ctx, sys_dirs[i]);
}


// -----------------------------------------------------------------------------
// public api
// -----------------------------------------------------------------------------

void font_sys_set_dirs(const struct str *dirs, size_t len)
{
    fonts_sys_clear_families();
    strbuf_arr_free(&fonts_sys.dirs);

    if (!dirs) {
        fonts_sys.custom_dirs = false;
        return;
    }

    fonts_sys.custom_dirs = true;
    for (size_t i = 0; i < len; ++i) {
        if (!dirs[i].len) continue;
        struct strbuf *slot = arr_add(&fonts_sys.dirs);
        strbuf_set(slot, dirs[i]);
    }
}

void font_sys_ensure(void)
{
    if (fonts_sys.scanned) return;
    fonts_ensure_ft();

    struct font_sys_scan_ctx ctx = {0};
    font_sys_seed_embedded(&ctx);
    size_t embedded_count = fonts_sys.families.len;

    if (fonts_sys.custom_dirs) {
        for (size_t i = 0; i < fonts_sys.dirs.len; ++i)
            font_sys_scan_dir(&ctx, strbuf_str(&fonts_sys.dirs.v[i]));
    }
    else {
        font_sys_scan_defaults(&ctx);
    }

    htable_free(&ctx.family_map);
    strbuf_free(&ctx.path_buf);

    // Pin embedded IBM Plex families at the top; sort discovered families after them.
    if (fonts_sys.families.len > embedded_count + 1) {
        qsort(
                &fonts_sys.families.v[embedded_count],
                fonts_sys.families.len - embedded_count,
                sizeof(*fonts_sys.families.v),
                font_sys_family_cmp);
    }
    for (size_t i = 0; i < fonts_sys.families.len; ++i)
        arr_sort(&fonts_sys.families.v[i].styles, font_sys_style_cmp);

    fonts_sys.scanned = true;
}

size_t font_sys_family_count(void)
{
    font_sys_ensure();
    return fonts_sys.families.len;
}

bool font_sys_family_at(size_t ix, struct font_family_info *out)
{
    assert(out);
    font_sys_ensure();
    if (ix >= fonts_sys.families.len) return false;

    const struct font_sys_family *fam = &fonts_sys.families.v[ix];
    *out = (struct font_family_info) {
        .name = strbuf_str(&fam->name),
        .style_count = fam->styles.len,
        .embedded = fam->embedded,
    };
    return true;
}

bool font_sys_style_at(
        size_t family_ix, size_t style_ix, struct font_style_info *out)
{
    assert(out);
    font_sys_ensure();
    if (family_ix >= fonts_sys.families.len) return false;

    const struct font_sys_family *fam = &fonts_sys.families.v[family_ix];
    if (style_ix >= fam->styles.len) return false;

    const struct font_sys_style *st = &fam->styles.v[style_ix];
    *out = (struct font_style_info) {
        .name = strbuf_str(&st->name),
        .path = strbuf_str(&st->path),
        .face = st->face,
        .bold = st->bold,
        .italic = st->italic,
        .embedded = st->embedded,
    };
    return true;
}

static enum font_face font_sys_fallback_face(struct str style)
{
    bool bold = str_contains_ci(style, str_lit("bold"));
    bool italic = str_contains_ci(style, str_lit("italic"));
    if (bold) return font_face_ui_bold;
    if (italic) return font_face_ui_italic;
    return font_face_ui;
}

size_t font_sys_pick_style_ix(
        size_t family_ix, struct str style, bool prefer_bold)
{
    font_sys_ensure();
    if (family_ix >= fonts_sys.families.len) return SIZE_MAX;

    const struct font_sys_family *fam = &fonts_sys.families.v[family_ix];
    if (!fam->styles.len) return SIZE_MAX;

    if (style.len) {
        for (size_t i = 0; i < fam->styles.len; ++i) {
            if (str_eq_ci(strbuf_str(&fam->styles.v[i].name), style))
                return i;
        }
    }

    bool want_bold = str_contains_ci(style, str_lit("bold"));
    bool want_italic = str_contains_ci(style, str_lit("italic"));

    size_t best_ix = 0;
    int best_score = -1;
    for (size_t i = 0; i < fam->styles.len; ++i) {
        const struct font_sys_style *st = &fam->styles.v[i];
        int score = 0;
        if (st->bold == want_bold) score += prefer_bold ? 4 : 3;
        if (st->italic == want_italic) score += prefer_bold ? 3 : 4;
        if (!st->bold && !st->italic) score += 1;
        if (score > best_score) {
            best_score = score;
            best_ix = i;
        }
    }
    return best_ix;
}

enum font_face font_sys_resolve(
        struct str family, struct str style, bool *opt_found)
{
    if (opt_found) *opt_found = false;
    font_sys_ensure();

    if (family.len) {
        size_t fam_ix = font_sys_find_family(nullptr, family);
        size_t st_ix = font_sys_pick_style_ix(fam_ix, style, true);
        if (st_ix != SIZE_MAX) {
            struct font_sys_style *st = &fonts_sys.families.v[fam_ix].styles.v[st_ix];
            if (st->face == font_face_nil && !st->load_failed && st->path.len) {
                st->face = font_load_file(strbuf_cstr(&st->path));
                st->load_failed = (st->face == font_face_nil);
            }
            if (st->face != font_face_nil) {
                if (opt_found) *opt_found = true;
                return st->face;
            }
        }
    }

    return font_sys_fallback_face(style);
}
