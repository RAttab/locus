/* preset.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// built-in export presets
// -----------------------------------------------------------------------------

static const struct io_export_preset io_export_presets[] = {
    {
        .id = io_export_preset_print_match,
        .key = str_lit("print-match"),
        .label = str_lit("Print (Match Map)"),
        .opts = {
            .format = image_format_png,
            .quality = io_print_def_quality,
            .lossless = false,
            .scope = io_print_active_level,
            .ppi = 0,
            .cell_in = 0.0,
            .show = { .grid = true, .lighting = true, .non_print = false },
            .tile = {
                .enabled = false,
                .paper = map_paper_letter,
                .orient = io_print_portrait,
                .custom = { .w_in = 8.5, .h_in = 11.0 },
                .margin_in = 0.25,
                .overlap_in = 0.25,
                .crop_marks = true,
            },
            .size_cap_bytes = 0,
        },
    },
    {
        .id = io_export_preset_letter_tiled,
        .key = str_lit("letter-tiled"),
        .label = str_lit("Letter Tiled (300 PPI)"),
        .opts = {
            .format = image_format_png,
            .quality = io_print_def_quality,
            .lossless = false,
            .scope = io_print_active_level,
            .ppi = 300,
            .cell_in = 0.0,
            .show = { .grid = true, .lighting = true, .non_print = false },
            .tile = {
                .enabled = true,
                .paper = map_paper_letter,
                .orient = io_print_portrait,
                .custom = { .w_in = 8.5, .h_in = 11.0 },
                .margin_in = 0.25,
                .overlap_in = 0.25,
                .crop_marks = true,
            },
            .size_cap_bytes = 0,
        },
    },
    {
        .id = io_export_preset_a4_tiled,
        .key = str_lit("a4-tiled"),
        .label = str_lit("A4 Tiled (300 PPI)"),
        .opts = {
            .format = image_format_png,
            .quality = io_print_def_quality,
            .lossless = false,
            .scope = io_print_active_level,
            .ppi = 300,
            .cell_in = 0.0,
            .show = { .grid = true, .lighting = true, .non_print = false },
            .tile = {
                .enabled = true,
                .paper = map_paper_a4,
                .orient = io_print_portrait,
                .custom = { .w_in = 210.0 / 25.4, .h_in = 297.0 / 25.4 },
                .margin_in = 6.0 / 25.4,
                .overlap_in = 6.0 / 25.4,
                .crop_marks = true,
            },
            .size_cap_bytes = 0,
        },
    },
    {
        .id = io_export_preset_vtt_webp,
        .key = str_lit("vtt-webp"),
        .label = str_lit("VTT WebP (100 PPI)"),
        .opts = {
            .format = image_format_webp,
            .quality = 85,
            .lossless = false,
            .scope = io_print_active_level,
            .ppi = 100,
            .cell_in = 1.0,
            .show = { .grid = false, .lighting = true, .non_print = false },
            .tile = {
                .enabled = false,
                .paper = map_paper_letter,
                .orient = io_print_portrait,
                .custom = { .w_in = 8.5, .h_in = 11.0 },
                .margin_in = 0.25,
                .overlap_in = 0.25,
                .crop_marks = true,
            },
            .size_cap_bytes = 0,
        },
    },
    {
        .id = io_export_preset_handout,
        .key = str_lit("handout"),
        .label = str_lit("Player Handout (150 PPI)"),
        .opts = {
            .format = image_format_jpeg,
            .quality = 85,
            .lossless = false,
            .scope = io_print_active_level,
            .ppi = 150,
            .cell_in = 1.0,
            .show = { .grid = false, .lighting = true, .non_print = false },
            .tile = {
                .enabled = false,
                .paper = map_paper_letter,
                .orient = io_print_portrait,
                .custom = { .w_in = 8.5, .h_in = 11.0 },
                .margin_in = 0.25,
                .overlap_in = 0.25,
                .crop_marks = true,
            },
            .size_cap_bytes = 10ULL << 20,
        },
    },
};
static_assert(array_len(io_export_presets) == io_export_preset_len - 1);

size_t io_export_preset_count(void)
{
    return array_len(io_export_presets);
}

const struct io_export_preset *io_export_preset_get(enum io_export_preset_id id)
{
    if (id <= io_export_preset_nil || id >= io_export_preset_len) return nullptr;
    return &io_export_presets[id - 1];
}

const struct io_export_preset *io_export_preset_at(size_t ix)
{
    if (ix >= array_len(io_export_presets)) return nullptr;
    return &io_export_presets[ix];
}

const struct io_export_preset *io_export_preset_find(struct str key)
{
    if (!key.len) return nullptr;
    for (size_t i = 0; i < array_len(io_export_presets); ++i) {
        if (str_eq_ci(key, io_export_presets[i].key))
            return &io_export_presets[i];
    }
    return nullptr;
}

const struct io_export_preset *io_export_preset_find_any(struct str name_or_key)
{
    if (!name_or_key.len) return nullptr;
    for (size_t i = 0; i < array_len(io_export_presets); ++i) {
        if (str_eq_ci(name_or_key, io_export_presets[i].key) ||
            str_eq_ci(name_or_key, io_export_presets[i].label))
        {
            return &io_export_presets[i];
        }
    }
    // Legacy aliases for removed per-paper untiled presets -> Print (Match Map).
    if (str_eq_ci(name_or_key, str_lit("ansi-d-300")) ||
        str_eq_ci(name_or_key, str_lit("ANSI D (24\xc3\x97" "36\" @ 300 PPI)")) ||
        str_eq_ci(name_or_key, str_lit("a1-300")) ||
        str_eq_ci(name_or_key, str_lit("A1 (300 PPI)")))
    {
        return io_export_preset_get(io_export_preset_print_match);
    }
    return nullptr;
}

bool io_export_preset_is_builtin_name(struct str name)
{
    return io_export_preset_find_any(str_trim(name)) != nullptr;
}


// -----------------------------------------------------------------------------
// user export presets lifecycle
// -----------------------------------------------------------------------------

void io_export_preset_def_free(struct io_export_preset_def *def)
{
    if (!def) return;
    strbuf_free(&def->name);
    *def = (struct io_export_preset_def) {0};
}

void io_export_preset_def_arr_free(io_export_preset_def_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        io_export_preset_def_free(&arr->v[i]);
    arr_free(arr);
}

struct io_export_preset_def io_export_preset_def_clone(
        const struct io_export_preset_def *src)
{
    assert(src);
    struct io_export_preset_def out = *src;
    out.name = strbuf_clone(&src->name);
    return out;
}

struct io_export_preset_def io_export_preset_def_from_builtin(
        enum io_export_preset_id id)
{
    const struct io_export_preset *p = io_export_preset_get(id);
    if (!p) p = io_export_preset_get(io_export_preset_default_id);
    assert(p);

    return (struct io_export_preset_def) {
        .name = strbuf_from(p->label),
        .opts = p->opts,
        .builtin = true,
    };
}

bool io_export_preset_def_valid(const struct io_export_preset_def *def)
{
    if (!def) return false;
    struct str raw_name = strbuf_str(&def->name);
    if (!map_valid_name(raw_name) || !str_trim(raw_name).len) return false;
    return io_print_opts_valid(&def->opts);
}

bool io_export_preset_def_eq(
        const struct io_export_preset_def *a, const struct io_export_preset_def *b)
{
    if (!a || !b) return false;
    return io_print_opts_eq(&a->opts, &b->opts);
}

void io_export_preset_cfg_free(struct io_export_preset_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->default_name);
    io_export_preset_def_arr_free(&cfg->user);
    *cfg = (struct io_export_preset_cfg) {0};
}

void io_export_preset_cfg_copy(
        struct io_export_preset_cfg *dst, const struct io_export_preset_cfg *src)
{
    assert(dst && src);
    if (dst == src) return;

    io_export_preset_cfg_free(dst);
    dst->default_name = strbuf_clone(&src->default_name);
    arr_reserve(&dst->user, src->user.len);
    for (size_t i = 0; i < src->user.len; ++i)
        arr_push(&dst->user, io_export_preset_def_clone(&src->user.v[i]));
}

void io_export_preset_cfg_default(struct io_export_preset_cfg *out)
{
    assert(out);
    io_export_preset_cfg_free(out);
}

struct io_export_preset_def *io_export_preset_cfg_find_user(
        struct io_export_preset_cfg *cfg, struct str name)
{
    return (struct io_export_preset_def *) io_export_preset_cfg_find_user_c(cfg, name);
}

const struct io_export_preset_def *io_export_preset_cfg_find_user_c(
        const struct io_export_preset_cfg *cfg, struct str name)
{
    name = str_trim(name);
    if (!cfg || !name.len) return nullptr;
    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (str_eq_ci(strbuf_str(&cfg->user.v[i].name), name))
            return &cfg->user.v[i];
    }
    return nullptr;
}

bool io_export_preset_cfg_find_any(
        const struct io_export_preset_cfg *cfg, struct str name,
        struct str *opt_out_key, struct io_print_opts *opt_out_opts)
{
    name = str_trim(name);
    if (!name.len) return false;

    const struct io_export_preset_def *u = io_export_preset_cfg_find_user_c(cfg, name);
    if (u) {
        if (opt_out_key) *opt_out_key = strbuf_str(&u->name);
        if (opt_out_opts) *opt_out_opts = u->opts;
        return true;
    }

    const struct io_export_preset *p = io_export_preset_find_any(name);
    if (p) {
        if (opt_out_key) *opt_out_key = p->key;
        if (opt_out_opts) *opt_out_opts = p->opts;
        return true;
    }
    return false;
}

struct io_export_preset_def io_export_preset_cfg_resolve_default(
        const struct io_export_preset_cfg *cfg)
{
    if (cfg && !strbuf_empty(&cfg->default_name)) {
        struct str def_name = strbuf_str(&cfg->default_name);
        const struct io_export_preset_def *u =
            io_export_preset_cfg_find_user_c(cfg, def_name);
        if (u) return io_export_preset_def_clone(u);

        const struct io_export_preset *p = io_export_preset_find_any(def_name);
        if (p) return io_export_preset_def_from_builtin(p->id);
    }
    return io_export_preset_def_from_builtin(io_export_preset_default_id);
}

bool io_export_preset_cfg_upsert(
        struct io_export_preset_cfg *cfg, const struct io_export_preset_def *def)
{
    assert(cfg && def);
    if (!io_export_preset_def_valid(def)) return false;

    struct str name = str_trim(strbuf_str(&def->name));
    if (!map_valid_name(name) || io_export_preset_is_builtin_name(name))
        return false;

    struct io_export_preset_def copy = io_export_preset_def_clone(def);
    strbuf_set(&copy.name, name);
    copy.builtin = false;

    struct io_export_preset_def *existing = io_export_preset_cfg_find_user(cfg, name);
    if (existing) {
        io_export_preset_def_free(existing);
        *existing = copy;
        return true;
    }

    if (cfg->user.len >= io_max_user_export_presets) {
        io_export_preset_def_free(&copy);
        return false;
    }
    arr_push(&cfg->user, copy);
    return true;
}

bool io_export_preset_cfg_remove(
        struct io_export_preset_cfg *cfg, struct str name)
{
    assert(cfg);
    name = str_trim(name);
    if (!name.len) return false;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (!str_eq_ci(strbuf_str(&cfg->user.v[i].name), name)) continue;
        bool was_default = str_eq_ci(strbuf_str(&cfg->default_name), name);
        io_export_preset_def_free(&cfg->user.v[i]);
        arr_erase(&cfg->user, i);
        if (was_default) strbuf_clear(&cfg->default_name);
        return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// (export-presets ...) codec helpers
// -----------------------------------------------------------------------------

static struct str io_export_fmt_str(enum image_format fmt)
{
    switch (fmt)
    {
    case image_format_png:  { return str_lit("png"); }
    case image_format_webp: { return str_lit("webp"); }
    case image_format_jpeg: { return str_lit("jpeg"); }
    default:                { return str_lit("png"); }
    }
}

static bool io_export_fmt_parse(struct str s, enum image_format *out)
{
    if (str_eq_ci(s, str_lit("png")))       { *out = image_format_png;  return true; }
    if (str_eq_ci(s, str_lit("webp")))      { *out = image_format_webp; return true; }
    if (str_eq_ci(s, str_lit("jpeg")) ||
        str_eq_ci(s, str_lit("jpg")))       { *out = image_format_jpeg; return true; }
    return false;
}

static struct str io_export_scope_str(enum io_print_scope s)
{
    return (s == io_print_all_levels) ? str_lit("all-levels") : str_lit("active-level");
}

static bool io_export_scope_parse(struct str s, enum io_print_scope *out)
{
    if (str_eq_ci(s, str_lit("active-level")) || str_eq_ci(s, str_lit("active_level"))) {
        *out = io_print_active_level;
        return true;
    }
    if (str_eq_ci(s, str_lit("all-levels")) || str_eq_ci(s, str_lit("all_levels"))) {
        *out = io_print_all_levels;
        return true;
    }
    return false;
}

static struct str io_export_orient_str(enum io_print_orient o)
{
    return (o == io_print_landscape) ? str_lit("landscape") : str_lit("portrait");
}

static bool io_export_orient_parse(struct str s, enum io_print_orient *out)
{
    if (str_eq_ci(s, str_lit("portrait")))  { *out = io_print_portrait;  return true; }
    if (str_eq_ci(s, str_lit("landscape"))) { *out = io_print_landscape; return true; }
    return false;
}

static bool io_export_read_name(
        struct reader *in, const char *err_msg, struct strbuf *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_str_view(in, &scratch, &s) || !reader_close(in)) return false;
    struct str trimmed = str_trim(s);
    if (!trimmed.len || str_has_char(trimmed, '\0')) {
        reader_err(in, err_msg);
        return false;
    }
    strbuf_set(out, str_utf8_trunc(trimmed, map_name_max));
    return true;
}

static bool io_export_read_f64_nonneg(
        struct reader *in, const char *field, double *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !reader_close(in)) return false;
    if (!isfinite(v) || v < 0.0) {
        reader_errf(in, "invalid %s %g", field, v);
        return false;
    }
    *out = (v == 0.0) ? 0.0 : v;
    return true;
}

static bool io_export_read_show(struct reader *in, struct io_print_opts *opts)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("grid"))) {
            if (!reader_bool(in, &opts->show.grid) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("lighting"))) {
            if (!reader_bool(in, &opts->show.lighting) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("non-print"))) {
            if (!reader_bool(in, &opts->show.non_print) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_export_read_tile(struct reader *in, struct io_print_opts *opts)
{
    struct str key = {0};
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &opts->tile.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("paper"))) {
            struct str s = {0};
            if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;
            if (str_eq_ci(s, str_lit("custom"))) {
                opts->tile.paper = map_paper_custom;
            }
            else {
                const struct map_paper *p = map_paper_find(s);
                if (!p) {
                    reader_errf(in, "invalid paper '%.*s'", str_fmt_n(s, 64));
                    return false;
                }
                opts->tile.paper = p->id;
            }
        }
        else if (str_eq(key, str_lit("orient"))) {
            struct str s = {0};
            if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in) ||
                !io_export_orient_parse(s, &opts->tile.orient))
            {
                reader_err(in, "invalid tile orientation");
                return false;
            }
        }
        else if (str_eq(key, str_lit("custom-w"))) {
            if (!io_export_read_f64_nonneg(in, "custom-w", &opts->tile.custom.w_in))
                return false;
        }
        else if (str_eq(key, str_lit("custom-h"))) {
            if (!io_export_read_f64_nonneg(in, "custom-h", &opts->tile.custom.h_in))
                return false;
        }
        else if (str_eq(key, str_lit("margin"))) {
            if (!io_export_read_f64_nonneg(in, "margin", &opts->tile.margin_in))
                return false;
        }
        else if (str_eq(key, str_lit("overlap"))) {
            if (!io_export_read_f64_nonneg(in, "overlap", &opts->tile.overlap_in))
                return false;
        }
        else if (str_eq(key, str_lit("crop-marks"))) {
            if (!reader_bool(in, &opts->tile.crop_marks) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_print_opts_read_field(
        struct reader *in, struct str key, struct io_print_opts *opts, bool *out_matched)
{
    *out_matched = true;
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};

    if (str_eq(key, str_lit("format"))) {
        struct str s = {0};
        if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in) ||
            !io_export_fmt_parse(s, &opts->format))
        {
            reader_err(in, "invalid export format");
            return false;
        }
        return true;
    }
    if (str_eq(key, str_lit("quality"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in)) return false;
        if (v > 100) {
            reader_errf(in, "invalid export quality %llu", (unsigned long long) v);
            return false;
        }
        opts->quality = (uint8_t) v;
        return true;
    }
    if (str_eq(key, str_lit("lossless")))
        return reader_bool(in, &opts->lossless) && reader_close(in);
    if (str_eq(key, str_lit("scope"))) {
        struct str s = {0};
        if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in) ||
            !io_export_scope_parse(s, &opts->scope))
        {
            reader_err(in, "invalid export scope");
            return false;
        }
        return true;
    }
    if (str_eq(key, str_lit("ppi"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in)) return false;
        if (v > map_grid_max_ppi) {
            reader_errf(in, "invalid export ppi %llu", (unsigned long long) v);
            return false;
        }
        opts->ppi = (uint32_t) v;
        return true;
    }
    if (str_eq(key, str_lit("cell-in")))
        return io_export_read_f64_nonneg(in, "cell-in", &opts->cell_in);
    if (str_eq(key, str_lit("show")))
        return io_export_read_show(in, opts);
    if (str_eq(key, str_lit("tile")))
        return io_export_read_tile(in, opts);
    if (str_eq(key, str_lit("size-cap-bytes")))
        return reader_u64(in, &opts->size_cap_bytes) && reader_close(in);

    *out_matched = false;
    return true;
}

static bool io_export_read_item(
        struct reader *in, struct io_export_preset_def *out)
{
    *out = (struct io_export_preset_def) { .opts = io_print_opts_default() };
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            if (!io_export_read_name(in, "invalid export preset name", &out->name))
                return false;
            continue;
        }
        bool matched = false;
        if (!io_print_opts_read_field(in, key, &out->opts, &matched))
            return false;
        if (!matched && (!reader_skip_rest(in) || !reader_close(in)))
            return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (!io_export_preset_def_valid(out)) {
        reader_err(in, "invalid export preset parameters");
        return false;
    }
    if (io_export_preset_is_builtin_name(strbuf_str(&out->name))) {
        reader_err(in, "user export preset name collides with built-in preset");
        return false;
    }
    return true;
}

static bool io_export_read_form(
        struct reader *in, struct io_export_preset_cfg *out)
{
    io_export_preset_cfg_default(out);
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("default"))) {
            if (!io_export_read_name(
                    in, "invalid default export preset name", &out->default_name))
            {
                return false;
            }
        }
        else if (str_eq(key, str_lit("preset"))) {
            if (out->user.len >= io_max_user_export_presets) {
                reader_errf(in, "too many user export presets (max %zu)",
                        io_max_user_export_presets);
                return false;
            }
            locus_cleanup(io_export_preset_def_free)
                struct io_export_preset_def def = {0};
            if (!io_export_read_item(in, &def)) return false;
            if (io_export_preset_cfg_find_user_c(out, strbuf_str(&def.name))) {
                reader_errf(in, "duplicate user export preset '%.*s'",
                        str_fmt_n(strbuf_str(&def.name), 64));
                return false;
            }
            arr_push(&out->user, def);
            def = (struct io_export_preset_def) {0};
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_export_cfg_load_reader(
        struct reader *in, struct io_export_preset_cfg *out)
{
    locus_cleanup(io_export_preset_cfg_free)
        struct io_export_preset_cfg parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("export-presets"))) {
            if (!io_export_read_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        io_export_preset_cfg_default(out);
        return true;
    }

    io_export_preset_cfg_free(out);
    *out = parsed;
    parsed = (struct io_export_preset_cfg) {0};
    return true;
}

bool io_export_preset_cfg_load_mem(
        struct io_export_preset_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        io_export_preset_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !io_export_cfg_load_reader(in, out)) {
        io_export_preset_cfg_default(out);
        return false;
    }
    return true;
}

bool io_export_preset_cfg_load(
        struct io_export_preset_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (config_open_file(&cfg, path, &in, &missing)) {
        if (missing) {
            io_export_preset_cfg_default(out);
            return true;
        }
        if (io_export_cfg_load_reader(in, out)) return true;
    }
    io_export_preset_cfg_default(out);
    return false;
}

static bool io_export_cfg_validate(const struct io_export_preset_cfg *cfg)
{
    if (!cfg) return false;
    if (cfg->user.len > io_max_user_export_presets) {
        errf("too many user export presets: %zu", cfg->user.len);
        return false;
    }
    if (!strbuf_empty(&cfg->default_name)) {
        struct str def_raw = strbuf_str(&cfg->default_name);
        if (!map_valid_name(def_raw) || !str_trim(def_raw).len) {
            err("invalid default export preset name");
            return false;
        }
    }

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct io_export_preset_def *d = &cfg->user.v[i];
        if (!io_export_preset_def_valid(d)) {
            errf("invalid user export preset at index %zu", i);
            return false;
        }
        struct str nm = str_trim(strbuf_str(&d->name));
        if (io_export_preset_is_builtin_name(nm)) {
            errf("user export preset '%.*s' collides with built-in",
                    str_fmt_n(nm, 64));
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&cfg->user.v[j].name)))) {
                errf("duplicate user export preset '%.*s'", str_fmt_n(nm, 64));
                return false;
            }
        }
    }
    return true;
}

static void io_print_opts_write_fields(
        struct writer *w, const struct io_print_opts *o, bool compact)
{
    writer_field_sym(w, "format", io_export_fmt_str(o->format));

    bool is_webp = (o->format == image_format_webp);
    bool is_lossy = (o->format == image_format_jpeg) || (is_webp && !o->lossless);
    if (!compact || is_lossy)
        writer_field_u64(w, "quality", (uint64_t) (o->quality ? o->quality : io_print_def_quality));
    if (!compact || (is_webp && o->lossless))
        writer_field_bool(w, "lossless", is_webp && o->lossless);

    writer_field_sym(w, "scope", io_export_scope_str(o->scope));
    writer_field_u64(w, "ppi", (uint64_t) o->ppi);
    writer_field_f64(w, "cell-in", o->cell_in);

    writer_open_nl(w);
    writer_sym_cstr(w, "show");
    writer_field_bool(w, "grid", o->show.grid);
    writer_field_bool(w, "lighting", o->show.lighting);
    writer_field_bool(w, "non-print", o->show.non_print);
    writer_close(w);

    if (!compact || o->tile.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "tile");
        writer_field_bool(w, "enabled", o->tile.enabled);
        writer_field_sym(w, "paper", map_paper_str(o->tile.paper));
        writer_field_sym(w, "orient", io_export_orient_str(o->tile.orient));
        if (!compact || o->tile.paper == map_paper_custom) {
            writer_field_f64(w, "custom-w", o->tile.custom.w_in);
            writer_field_f64(w, "custom-h", o->tile.custom.h_in);
        }
        writer_field_f64(w, "margin", o->tile.margin_in);
        writer_field_f64(w, "overlap", o->tile.overlap_in);
        writer_field_bool(w, "crop-marks", o->tile.crop_marks);
        writer_close(w);
    }

    if (!compact || o->size_cap_bytes > 0)
        writer_field_u64(w, "size-cap-bytes", o->size_cap_bytes);
}

static void io_export_write_item(
        struct writer *w, const struct io_export_preset_def *d)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "preset");
    writer_field_str(w, "name", str_trim(strbuf_str(&d->name)));
    io_print_opts_write_fields(w, &d->opts, false);
    writer_close(w);
}

bool io_export_preset_cfg_save_mem(
        const struct io_export_preset_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);
    if (!io_export_cfg_validate(cfg)) return false;

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    const struct io_export_preset *def_b =
        io_export_preset_get(io_export_preset_default_id);
    struct str def_name = strbuf_empty(&cfg->default_name)
        ? def_b->label : str_trim(strbuf_str(&cfg->default_name));

    writer_open_form(w, "export-presets");
    writer_field_str(w, "default", def_name);
    for (size_t i = 0; i < cfg->user.len; ++i)
        io_export_write_item(w, &cfg->user.v[i]);
    writer_close(w);
    return config_commit(&c);
}

bool io_export_preset_cfg_save(
        const struct io_export_preset_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!io_export_preset_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("export-presets"), strbuf_str(&form_buf));
}
