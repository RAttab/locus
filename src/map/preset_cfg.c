/* preset_cfg.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// (map-presets ...) codec
// -----------------------------------------------------------------------------

#define map_preset_read_enum(in_, enum_ty_, len_, str_fn_, label_, out_) ({              \
    struct reader *in_r_ = (in_);                                                        \
    enum_ty_ *out_p_ = (out_);                                                           \
    locus_cleanup(strbuf_free) struct strbuf scratch_ = {0};                             \
    struct str s_ = {0};                                                                 \
    bool ok_ = false;                                                                    \
    if (reader_sym_or_str(in_r_, &scratch_, &s_) && reader_close(in_r_)) {               \
        for (enum_ty_ v_ = 0; v_ < (len_); ++v_) {                                       \
            if (str_eq_ci(s_, str_fn_(v_))) {                                            \
                *out_p_ = v_;                                                            \
                ok_ = true;                                                              \
                break;                                                                   \
            }                                                                            \
        }                                                                                \
        if (!ok_) reader_errf(in_r_, "invalid %s '%.*s'", (label_), str_fmt_n(s_, 64));  \
    }                                                                                    \
    ok_;                                                                                 \
})

static bool map_preset_read_paper(struct reader *in, enum map_paper_id *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    if (str_eq_ci(s, str_lit("custom"))) {
        *out = map_paper_custom;
        return true;
    }
    const struct map_paper *p = map_paper_find(s);
    if (p) {
        *out = p->id;
        return true;
    }
    reader_errf(in, "invalid paper '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_preset_read_u32_range(
        struct reader *in, const char *field, uint32_t min, uint32_t max, uint32_t *out)
{
    uint64_t v = 0;
    if (!reader_u64(in, &v) || !reader_close(in)) return false;
    if (v < min || v > max) {
        reader_errf(in, "%s out of range: %lu", field, v);
        return false;
    }
    *out = (uint32_t) v;
    return true;
}

bool map_cfg_read_name(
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

static bool map_preset_read_pos_f64(struct reader *in, const char *field, double *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !reader_close(in)) return false;
    if (!f64_is_pos(v)) {
        reader_errf(in, "invalid %s %g (must be finite > 0)", field, v);
        return false;
    }
    *out = v;
    return true;
}

static bool map_preset_read_nonneg_f64(struct reader *in, const char *field, double *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !reader_close(in)) return false;
    if (!isfinite(v) || v < 0.0) {
        reader_errf(in, "invalid %s %g (must be finite >= 0)", field, v);
        return false;
    }
    *out = (v == 0.0) ? 0.0 : v;
    return true;
}

struct map_preset_paper_seen
{
    bool w;
    bool h;
    bool unit;
};

static bool map_preset_read_item_field(
        struct reader *in, struct str key,
        struct map_preset_paper_seen *seen, struct map_preset_def *out)
{
    if (str_eq(key, str_lit("name")))
        return map_cfg_read_name(in, "invalid preset name", &out->name);
    if (str_eq(key, str_lit("mode"))) {
        return map_preset_read_enum(
                in, enum map_size_mode, map_size_mode_len,
                map_size_mode_str, "sizing mode", &out->mode);
    }
    if (str_eq(key, str_lit("w")))
        return map_preset_read_u32_range(in, "preset w", 1, map_grid_max_dim, &out->w);
    if (str_eq(key, str_lit("h")))
        return map_preset_read_u32_range(in, "preset h", 1, map_grid_max_dim, &out->h);
    if (str_eq(key, str_lit("paper")))
        return map_preset_read_paper(in, &out->paper.id);
    if (str_eq(key, str_lit("paper-unit"))) {
        seen->unit = true;
        return map_preset_read_enum(
                in, enum map_paper_unit, map_paper_unit_len,
                map_paper_unit_str, "paper unit", &out->paper.unit);
    }
    if (str_eq(key, str_lit("paper-w"))) {
        seen->w = true;
        return map_preset_read_pos_f64(in, "paper-w", &out->paper.w_in);
    }
    if (str_eq(key, str_lit("paper-h"))) {
        seen->h = true;
        return map_preset_read_pos_f64(in, "paper-h", &out->paper.h_in);
    }
    if (str_eq(key, str_lit("margin")))
        return map_preset_read_nonneg_f64(in, "margin", &out->paper.margin_in);
    if (str_eq(key, str_lit("kind"))) {
        return map_preset_read_enum(
                in, enum map_grid_kind, map_grid_kind_len,
                map_grid_kind_str, "grid kind", &out->kind);
    }
    if (str_eq(key, str_lit("unit"))) {
        return map_preset_read_enum(
                in, enum map_unit, map_unit_len,
                map_unit_str, "grid unit", &out->unit);
    }
    if (str_eq(key, str_lit("cell-scale")))
        return map_preset_read_pos_f64(in, "cell-scale", &out->cell.scale);
    if (str_eq(key, str_lit("cell-in")))
        return map_preset_read_pos_f64(in, "cell-in", &out->cell.in);
    if (str_eq(key, str_lit("ppi"))) {
        return map_preset_read_u32_range(
                in, "ppi", map_grid_min_ppi, map_grid_max_ppi, &out->ppi);
    }
    if (str_eq(key, str_lit("export-preset")))
        return map_cfg_read_name(in, "invalid export preset name", &out->export_preset);
    return reader_skip_rest(in) && reader_close(in);
}

static bool map_preset_read_item(struct reader *in, struct map_preset_def *out)
{
    *out = (struct map_preset_def) {
        .mode = map_size_grid,
        .w = 20,
        .h = 20,
        .paper = {
            .id = map_paper_custom,
            .unit = map_paper_in,
            .w_in = 20.0,
            .h_in = 20.0,
            .margin_in = 0.0,
        },
        .kind = map_grid_square,
        .unit = map_unit_ft,
        .cell = {
            .in = map_grid_default_cell_in,
            .scale = map_grid_default_cell_scale,
        },
        .ppi = map_grid_default_ppi,
        .builtin = false,
    };

    struct str key = {0};
    struct map_preset_paper_seen seen = {0};
    while (reader_next_form(in, &key)) {
        if (!map_preset_read_item_field(in, key, &seen, out)) return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (out->mode == map_size_print && out->paper.id != map_paper_custom) {
        const struct map_paper *p = map_paper_get(out->paper.id);
        if (p) {
            if (!seen.w) out->paper.w_in = p->w_in;
            if (!seen.h) out->paper.h_in = p->h_in;
            if (!seen.unit) out->paper.unit = p->unit;
        }
    }

    struct map_grid g = {0};
    if (!map_preset_def_valid(out, &g)) {
        reader_err(in, "invalid map preset parameters");
        return false;
    }
    if (map_preset_is_builtin_name(strbuf_str(&out->name))) {
        reader_err(in, "user preset name collides with built-in preset");
        return false;
    }
    out->w = g.w;
    out->h = g.h;
    out->cell.in = g.cell.in;
    return true;
}

static bool map_preset_read_form(struct reader *in, void *out_p)
{
    struct map_preset_cfg *out = out_p;
    map_preset_cfg_default(out);
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("units"))) {
            if (!map_preset_read_enum(
                    in, enum map_unit_system, map_unit_system_len,
                    map_unit_system_str, "unit system", &out->units))
            {
                return false;
            }
        }
        else if (str_eq(key, str_lit("default"))) {
            if (!map_cfg_read_name(in, "invalid default preset name", &out->default_name))
                return false;
        }
        else if (str_eq(key, str_lit("preset"))) {
            if (out->user.len >= map_max_user_presets) {
                reader_errf(in, "too many user presets (max %zu)", map_max_user_presets);
                return false;
            }
            locus_cleanup(map_preset_def_free) struct map_preset_def def = {0};
            if (!map_preset_read_item(in, &def)) return false;
            if (map_preset_cfg_find_user_c(out, strbuf_str(&def.name))) {
                reader_errf(in, "duplicate user preset '%.*s'",
                        str_fmt_n(strbuf_str(&def.name), 64));
                return false;
            }
            arr_push(&out->user, def);
            def = (struct map_preset_def) {0};
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static void map_preset_cfg_codec_default(void *out) { map_preset_cfg_default(out); }
static void map_preset_cfg_codec_free(void *cfg) { map_preset_cfg_free(cfg); }
static bool map_preset_cfg_codec_save_mem(const void *cfg, struct strbuf *out)
{
    return map_preset_cfg_save_mem(cfg, out);
}

static const struct map_cfg_codec map_preset_cfg_codec = {
    .form_name = str_lit("map-presets"),
    .cfg_size = sizeof(struct map_preset_cfg),
    .set_default = map_preset_cfg_codec_default,
    .free_cfg = map_preset_cfg_codec_free,
    .read_form = map_preset_read_form,
    .save_mem = map_preset_cfg_codec_save_mem,
};

bool map_preset_cfg_load_mem(
        struct map_preset_cfg *out, struct str name, struct str src)
{
    return map_cfg_load_mem(&map_preset_cfg_codec, name, src, out);
}

bool map_preset_cfg_load(struct map_preset_cfg *out, struct str path)
{
    return map_cfg_load(&map_preset_cfg_codec, path, out);
}

bool map_cfg_validate_names(const struct map_cfg_name_spec *s)
{
    assert(s && s->kind && s->is_builtin && s->stride >= sizeof(struct strbuf));
    if (s->count > s->max_count) {
        errf("too many user %s: %zu", s->kind, s->count);
        return false;
    }
    if (s->default_name && !strbuf_empty(s->default_name)) {
        struct str def_raw = strbuf_str(s->default_name);
        if (!map_valid_name(def_raw) || !str_trim(def_raw).len) {
            errf("invalid default %s name", s->kind);
            return false;
        }
    }

    const uint8_t *base = s->items;
    for (size_t i = 0; i < s->count; ++i) {
        const struct strbuf *ni_buf = (const struct strbuf *) (base + i * s->stride);
        struct str nm = str_trim(strbuf_str(ni_buf));
        if (!nm.len || s->is_builtin(nm)) {
            errf("user %s '%.*s' collides with built-in", s->kind, str_fmt_n(nm, 64));
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            const struct strbuf *nj_buf = (const struct strbuf *) (base + j * s->stride);
            if (str_eq_ci(nm, str_trim(strbuf_str(nj_buf)))) {
                errf("duplicate user %s '%.*s'", s->kind, str_fmt_n(nm, 64));
                return false;
            }
        }
    }

    if (s->item.valid) {
        for (size_t i = 0; i < s->count; ++i) {
            if (!s->item.valid(base + i * s->stride)) {
                if (s->item.label) errf("invalid user %s at index %zu", s->item.label, i);
                return false;
            }
        }
    }
    return true;
}

static bool map_preset_cfg_item_valid(const void *p)
{
    return map_preset_def_valid(p, nullptr);
}

static bool map_preset_cfg_validate(const struct map_preset_cfg *cfg)
{
    static_assert(offsetof(struct map_preset_def, name) == 0);
    if (!cfg) return false;
    if (cfg->units >= map_unit_system_len) {
        errf("invalid unit system: %u", cfg->units);
        return false;
    }
    return map_cfg_validate_names(&(struct map_cfg_name_spec) {
        .kind = "presets",
        .default_name = &cfg->default_name,
        .items = cfg->user.v,
        .count = cfg->user.len,
        .stride = sizeof(*cfg->user.v),
        .max_count = map_max_user_presets,
        .is_builtin = map_preset_is_builtin_name,
        .item = { .valid = map_preset_cfg_item_valid, .label = "preset" },
    });
}

bool map_preset_cfg_save_mem(
        const struct map_preset_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);
    if (!map_preset_cfg_validate(cfg)) return false;

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    writer_open_form(w, "map-presets");
    writer_field_sym(w, "units", map_unit_system_str(cfg->units));
    if (!strbuf_empty(&cfg->default_name))
        writer_field_str(w, "default", str_trim(strbuf_str(&cfg->default_name)));

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_preset_def *d = &cfg->user.v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "preset");
        writer_field_str(w, "name", str_trim(strbuf_str(&d->name)));
        writer_field_sym(w, "mode", map_size_mode_str(d->mode));
        if (d->mode == map_size_grid) {
            writer_field_u64(w, "w", d->w);
            writer_field_u64(w, "h", d->h);
        }
        else {
            writer_field_sym(w, "paper", map_paper_str(d->paper.id));
            writer_field_sym(w, "paper-unit", map_paper_unit_str(d->paper.unit));
            writer_field_f64(w, "paper-w", d->paper.w_in);
            writer_field_f64(w, "paper-h", d->paper.h_in);
            writer_field_f64(w, "margin", d->paper.margin_in);
            writer_field_f64(w, "cell-in", d->cell.in);
        }
        writer_field_sym(w, "kind", map_grid_kind_str(d->kind));
        writer_field_sym(w, "unit", map_unit_str(d->unit));
        writer_field_f64(w, "cell-scale", d->cell.scale);
        writer_field_u64(w, "ppi", d->ppi);
        struct str ep = str_trim(strbuf_str(&d->export_preset));
        if (ep.len) writer_field_str(w, "export-preset", ep);
        writer_close(w);
    }
    writer_close(w);
    return config_commit(&c);
}

bool map_preset_cfg_save(const struct map_preset_cfg *cfg, struct str path)
{
    return map_cfg_save(&map_preset_cfg_codec, cfg, path);
}


// -----------------------------------------------------------------------------
// (prefs ...) codec & shared config helpers
// -----------------------------------------------------------------------------

struct map_cfg_load_ctx
{
    const struct map_cfg_codec *codec;
    void *out;
};

static bool map_cfg_load_trampoline(struct reader *in, void *ctx)
{
    const struct map_cfg_load_ctx *c = ctx;
    return map_cfg_load_reader(c->codec, in, c->out);
}

bool map_cfg_load_reader(
        const struct map_cfg_codec *codec, struct reader *in, void *out)
{
    assert(codec && codec->form_name.len && codec->cfg_size &&
           codec->set_default && codec->read_form && in && out);

    alignas(max_align_t) uint8_t parsed[256] = {0};
    assert(codec->cfg_size <= sizeof(parsed));

    bool found = false;
    struct str form = {0};
    while (reader_next_form(in, &form)) {
        if (str_eq(form, codec->form_name)) {
            if (!codec->read_form(in, parsed)) goto fail;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            goto fail;
        }
    }
    if (!reader_ok(in)) goto fail;

    if (!found) {
        codec->set_default(out);
        return true;
    }

    if (codec->free_cfg) codec->free_cfg(out);
    memcpy(out, parsed, codec->cfg_size);
    return true;

fail:
    if (codec->free_cfg) codec->free_cfg(parsed);
    return false;
}

bool map_cfg_load_mem(
        const struct map_cfg_codec *codec, struct str name, struct str src, void *out)
{
    assert(codec && codec->set_default && out);
    struct map_cfg_load_ctx ctx = { .codec = codec, .out = out };
    bool empty = false;
    bool ok = config_load_mem(name, src, map_cfg_load_trampoline, &ctx, &empty);
    if (!ok || empty) codec->set_default(out);
    return ok;
}

bool map_cfg_load(
        const struct map_cfg_codec *codec, struct str path, void *out)
{
    assert(codec && codec->set_default && out);
    struct map_cfg_load_ctx ctx = { .codec = codec, .out = out };
    bool missing = false;
    bool ok = config_load_file(path, map_cfg_load_trampoline, &ctx, &missing);
    if (!ok || missing) codec->set_default(out);
    return ok;
}

bool map_cfg_save(
        const struct map_cfg_codec *codec, const void *cfg, struct str path)
{
    assert(codec && codec->form_name.len && codec->save_mem && cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!codec->save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, codec->form_name, strbuf_str(&form_buf));
}

static bool map_cfg_read_rgba(
        struct reader *in, struct strbuf *, const char *field, struct rgba *out)
{
    if (!reader_rgba_compat(in, out) || !reader_close(in)) {
        reader_errf(in, "invalid %s", field);
        return false;
    }
    return true;
}

static void map_cfg_write_rgba(struct writer *w, const char *key, struct rgba c)
{
    locus_cleanup(strbuf_free) struct strbuf hex = {0};
    rgba_fmt_hex(c, &hex);
    writer_field_str(w, key, strbuf_str(&hex));
}

void map_prefs_cfg_default(struct map_prefs_cfg *out)
{
    assert(out);
    *out = (struct map_prefs_cfg) {
        .highlight_tint = map_default_highlight_tint,
        .gpu_cache_mb = map_prefs_gpu_cache_auto_mb,
        .autosave_sec = map_prefs_autosave_def_sec,
        .light_quality = map_light_quality_auto,
        .draft_mode = map_draft_auto,
        .backup_on_save = true,
        .nonprint_outline = true,
    };
}

static bool map_prefs_read_form(struct reader *in, void *out_p)
{
    struct map_prefs_cfg *out = out_p;
    map_prefs_cfg_default(out);
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};
    bool seen_quality = false;

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("highlight-tint"))) {
            if (!map_cfg_read_rgba(in, &scratch, "highlight-tint", &out->highlight_tint))
                return false;
        }
        else if (str_eq(key, str_lit("gpu-cache-mb"))) {
            if (reader_peek(in) == token_symbol) {
                struct str sym = {0};
                if (!reader_sym(in, &sym) || !reader_close(in)) return false;
                if (!str_eq_ci(sym, str_lit("auto"))) {
                    reader_errf(in, "invalid gpu-cache-mb '%.*s'", str_fmt_n(sym, 64));
                    return false;
                }
                out->gpu_cache_mb = map_prefs_gpu_cache_auto_mb;
            }
            else {
                uint64_t v = 0;
                if (!reader_u64(in, &v) || !reader_close(in)) return false;
                out->gpu_cache_mb = map_prefs_clamp_gpu_mb(v);
            }
        }
        else if (str_eq(key, str_lit("autosave-sec"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in)) return false;
            out->autosave_sec = map_prefs_snap_autosave_sec(v);
        }
        else if (str_eq(key, str_lit("light-quality"))) {
            seen_quality = true;
            if (!map_preset_read_enum(
                    in, enum map_light_quality, map_light_quality_len,
                    map_light_quality_str, "light quality", &out->light_quality))
            {
                return false;
            }
        }
        else if (str_eq(key, str_lit("draft-mode"))) {
            if (!map_preset_read_enum(
                    in, enum map_draft_mode, map_draft_mode_len,
                    map_draft_mode_str, "draft mode", &out->draft_mode))
            {
                return false;
            }
        }
        else if (str_eq(key, str_lit("light-scale"))) {
            double v = 0.0;
            if (!reader_f64(in, &v) || !reader_close(in)) return false;
            if (!f64_is_pos(v)) {
                reader_errf(in, "invalid light-scale %g", v);
                return false;
            }
            if (!seen_quality) out->light_quality = map_prefs_migrate_light_scale(v);
        }
        else if (str_eq(key, str_lit("backup-on-save"))) {
            bool v = true;
            if (!reader_bool(in, &v) || !reader_close(in)) return false;
            out->backup_on_save = v;
        }
        else if (str_eq(key, str_lit("nonprint-outline"))) {
            bool v = true;
            if (!reader_bool(in, &v) || !reader_close(in)) return false;
            out->nonprint_outline = v;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static void map_prefs_cfg_codec_default(void *out) { map_prefs_cfg_default(out); }
static bool map_prefs_cfg_codec_save_mem(const void *cfg, struct strbuf *out)
{
    return map_prefs_cfg_save_mem(cfg, out);
}

static const struct map_cfg_codec map_prefs_cfg_codec = {
    .form_name = str_lit("prefs"),
    .cfg_size = sizeof(struct map_prefs_cfg),
    .set_default = map_prefs_cfg_codec_default,
    .free_cfg = nullptr,
    .read_form = map_prefs_read_form,
    .save_mem = map_prefs_cfg_codec_save_mem,
};

bool map_prefs_cfg_load_mem(
        struct map_prefs_cfg *out, struct str name, struct str src)
{
    return map_cfg_load_mem(&map_prefs_cfg_codec, name, src, out);
}

bool map_prefs_cfg_load(struct map_prefs_cfg *out, struct str path)
{
    return map_cfg_load(&map_prefs_cfg_codec, path, out);
}

bool map_prefs_cfg_save_mem(const struct map_prefs_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    enum map_light_quality light_quality =
        map_prefs_clamp_light_quality(cfg->light_quality);
    enum map_draft_mode draft_mode =
        map_prefs_clamp_draft_mode(cfg->draft_mode);

    writer_open_form(w, "prefs");
    map_cfg_write_rgba(w, "highlight-tint", cfg->highlight_tint);
    uint32_t gpu_mb = map_prefs_clamp_gpu_mb(cfg->gpu_cache_mb);
    if (gpu_mb == map_prefs_gpu_cache_auto_mb)
        writer_field_sym(w, "gpu-cache-mb", str_lit("auto"));
    else
        writer_field_u64(w, "gpu-cache-mb", gpu_mb);
    writer_field_u64(w, "autosave-sec", map_prefs_snap_autosave_sec(cfg->autosave_sec));
    writer_field_sym(w, "light-quality", map_light_quality_str(light_quality));
    writer_field_sym(w, "draft-mode", map_draft_mode_str(draft_mode));
    writer_field_bool(w, "backup-on-save", cfg->backup_on_save);
    writer_field_bool(w, "nonprint-outline", cfg->nonprint_outline);
    writer_close(w);
    return config_commit(&c);
}

bool map_prefs_cfg_save(const struct map_prefs_cfg *cfg, struct str path)
{
    return map_cfg_save(&map_prefs_cfg_codec, cfg, path);
}

#undef map_preset_read_enum
