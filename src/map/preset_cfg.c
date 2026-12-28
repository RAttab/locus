/* preset_cfg.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// (map-presets ...) codec
// -----------------------------------------------------------------------------

static bool map_preset_read_grid_kind(struct reader *in, enum map_grid_kind *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    for (enum map_grid_kind k = 0; k < map_grid_kind_len; ++k) {
        if (str_eq_ci(s, map_grid_kind_str(k))) {
            *out = k;
            return true;
        }
    }
    reader_errf(in, "invalid grid kind '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_preset_read_unit(struct reader *in, enum map_unit *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    for (enum map_unit u = 0; u < map_unit_len; ++u) {
        if (str_eq_ci(s, map_unit_str(u))) {
            *out = u;
            return true;
        }
    }
    reader_errf(in, "invalid grid unit '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_preset_read_size_mode(struct reader *in, enum map_size_mode *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    for (enum map_size_mode m = 0; m < map_size_mode_len; ++m) {
        if (str_eq_ci(s, map_size_mode_str(m))) {
            *out = m;
            return true;
        }
    }
    reader_errf(in, "invalid sizing mode '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_preset_read_paper_unit(struct reader *in, enum map_paper_unit *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    for (enum map_paper_unit u = 0; u < map_paper_unit_len; ++u) {
        if (str_eq_ci(s, map_paper_unit_str(u))) {
            *out = u;
            return true;
        }
    }
    reader_errf(in, "invalid paper unit '%.*s'", str_fmt_n(s, 64));
    return false;
}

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

static bool map_preset_read_unit_system(struct reader *in, enum map_unit_system *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;

    for (enum map_unit_system u = 0; u < map_unit_system_len; ++u) {
        if (str_eq_ci(s, map_unit_system_str(u))) {
            *out = u;
            return true;
        }
    }
    reader_errf(in, "invalid unit system '%.*s'", str_fmt_n(s, 64));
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

static bool map_preset_read_name(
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
    bool has_pw = false, has_ph = false, has_punit = false;

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            if (!map_preset_read_name(in, "invalid preset name", &out->name)) return false;
        }
        else if (str_eq(key, str_lit("mode"))) {
            if (!map_preset_read_size_mode(in, &out->mode)) return false;
        }
        else if (str_eq(key, str_lit("w"))) {
            if (!map_preset_read_u32_range(in, "preset w", 1, map_grid_max_dim, &out->w))
                return false;
        }
        else if (str_eq(key, str_lit("h"))) {
            if (!map_preset_read_u32_range(in, "preset h", 1, map_grid_max_dim, &out->h))
                return false;
        }
        else if (str_eq(key, str_lit("paper"))) {
            if (!map_preset_read_paper(in, &out->paper.id)) return false;
        }
        else if (str_eq(key, str_lit("paper-unit"))) {
            if (!map_preset_read_paper_unit(in, &out->paper.unit)) return false;
            has_punit = true;
        }
        else if (str_eq(key, str_lit("paper-w"))) {
            if (!map_preset_read_pos_f64(in, "paper-w", &out->paper.w_in)) return false;
            has_pw = true;
        }
        else if (str_eq(key, str_lit("paper-h"))) {
            if (!map_preset_read_pos_f64(in, "paper-h", &out->paper.h_in)) return false;
            has_ph = true;
        }
        else if (str_eq(key, str_lit("margin"))) {
            if (!map_preset_read_nonneg_f64(in, "margin", &out->paper.margin_in)) return false;
        }
        else if (str_eq(key, str_lit("kind"))) {
            if (!map_preset_read_grid_kind(in, &out->kind)) return false;
        }
        else if (str_eq(key, str_lit("unit"))) {
            if (!map_preset_read_unit(in, &out->unit)) return false;
        }
        else if (str_eq(key, str_lit("cell-scale"))) {
            if (!map_preset_read_pos_f64(in, "cell-scale", &out->cell.scale)) return false;
        }
        else if (str_eq(key, str_lit("cell-in"))) {
            if (!map_preset_read_pos_f64(in, "cell-in", &out->cell.in)) return false;
        }
        else if (str_eq(key, str_lit("ppi"))) {
            if (!map_preset_read_u32_range(
                    in, "ppi", map_grid_min_ppi, map_grid_max_ppi, &out->ppi))
            {
                return false;
            }
        }
        else if (str_eq(key, str_lit("export-preset"))) {
            if (!map_preset_read_name(
                    in, "invalid export preset name", &out->export_preset))
            {
                return false;
            }
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (out->mode == map_size_print && out->paper.id != map_paper_custom) {
        const struct map_paper *p = map_paper_get(out->paper.id);
        if (p) {
            if (!has_pw) out->paper.w_in = p->w_in;
            if (!has_ph) out->paper.h_in = p->h_in;
            if (!has_punit) out->paper.unit = p->unit;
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

static bool map_preset_read_form(struct reader *in, struct map_preset_cfg *out)
{
    map_preset_cfg_default(out);
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("units"))) {
            if (!map_preset_read_unit_system(in, &out->units)) return false;
        }
        else if (str_eq(key, str_lit("default"))) {
            if (!map_preset_read_name(in, "invalid default preset name", &out->default_name))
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

static bool map_preset_cfg_load_reader(
        struct reader *in, struct map_preset_cfg *out)
{
    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("map-presets"))) {
            if (!map_preset_read_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_preset_cfg_default(out);
        return true;
    }

    map_preset_cfg_free(out);
    *out = parsed;
    parsed = (struct map_preset_cfg) {0};
    return true;
}

bool map_preset_cfg_load_mem(
        struct map_preset_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_preset_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_preset_cfg_load_reader(in, out)) {
        map_preset_cfg_default(out);
        return false;
    }
    return true;
}

bool map_preset_cfg_load(struct map_preset_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (config_open_file(&cfg, path, &in, &missing)) {
        if (missing) {
            map_preset_cfg_default(out);
            return true;
        }
        if (map_preset_cfg_load_reader(in, out)) return true;
    }
    map_preset_cfg_default(out);
    return false;
}

static bool map_preset_cfg_validate(const struct map_preset_cfg *cfg)
{
    if (!cfg) return false;
    if (cfg->units >= map_unit_system_len) {
        errf("invalid unit system: %u", cfg->units);
        return false;
    }
    if (cfg->user.len > map_max_user_presets) {
        errf("too many user presets: %zu", cfg->user.len);
        return false;
    }
    if (!strbuf_empty(&cfg->default_name)) {
        struct str def_raw = strbuf_str(&cfg->default_name);
        if (!map_valid_name(def_raw) || !str_trim(def_raw).len) {
            err("invalid default preset name");
            return false;
        }
    }

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_preset_def *d = &cfg->user.v[i];
        if (!map_preset_def_valid(d, nullptr)) {
            errf("invalid user preset at index %zu", i);
            return false;
        }
        struct str nm = str_trim(strbuf_str(&d->name));
        if (map_preset_is_builtin_name(nm)) {
            errf("user preset '%.*s' collides with built-in", str_fmt_n(nm, 64));
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&cfg->user.v[j].name)))) {
                errf("duplicate user preset '%.*s'", str_fmt_n(nm, 64));
                return false;
            }
        }
    }
    return true;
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
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_preset_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("map-presets"), strbuf_str(&form_buf));
}


// -----------------------------------------------------------------------------
// (prefs ...) codec & shared config helpers
// -----------------------------------------------------------------------------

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

static uint32_t map_prefs_clamp_gpu_mb(uint64_t mb)
{
    return (uint32_t) locus_bound(
            mb, (uint64_t) map_prefs_gpu_cache_min_mb,
            (uint64_t) map_prefs_gpu_cache_max_mb);
}

void map_prefs_cfg_default(struct map_prefs_cfg *out)
{
    assert(out);
    *out = (struct map_prefs_cfg) {
        .highlight_tint = map_default_highlight_tint,
        .gpu_cache_mb = map_prefs_gpu_cache_def_mb,
        .autosave_sec = map_prefs_autosave_def_sec,
        .light_scale = map_prefs_light_scale_def,
        .backup_on_save = true,
        .nonprint_outline = true,
    };
}

static bool map_prefs_read_form(struct reader *in, struct map_prefs_cfg *out)
{
    map_prefs_cfg_default(out);
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("highlight-tint"))) {
            if (!map_cfg_read_rgba(in, &scratch, "highlight-tint", &out->highlight_tint))
                return false;
        }
        else if (str_eq(key, str_lit("gpu-cache-mb"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in)) return false;
            out->gpu_cache_mb = map_prefs_clamp_gpu_mb(v);
        }
        else if (str_eq(key, str_lit("autosave-sec"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in)) return false;
            out->autosave_sec = map_prefs_snap_autosave_sec(v);
        }
        else if (str_eq(key, str_lit("light-scale"))) {
            double v = 0.0;
            if (!reader_f64(in, &v) || !reader_close(in)) return false;
            if (!f64_is_pos(v)) {
                reader_errf(in, "invalid light-scale %g", v);
                return false;
            }
            out->light_scale = map_prefs_snap_light_scale(v);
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

static bool map_prefs_cfg_load_reader(struct reader *in, struct map_prefs_cfg *out)
{
    struct map_prefs_cfg parsed = {0};
    map_prefs_cfg_default(&parsed);
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("prefs"))) {
            if (!map_prefs_read_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_prefs_cfg_default(out);
        return true;
    }

    *out = parsed;
    return true;
}

bool map_prefs_cfg_load_mem(
        struct map_prefs_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_prefs_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_prefs_cfg_load_reader(in, out)) {
        map_prefs_cfg_default(out);
        return false;
    }
    return true;
}

bool map_prefs_cfg_load(struct map_prefs_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (config_open_file(&cfg, path, &in, &missing)) {
        if (missing) {
            map_prefs_cfg_default(out);
            return true;
        }
        if (map_prefs_cfg_load_reader(in, out)) return true;
    }
    map_prefs_cfg_default(out);
    return false;
}

bool map_prefs_cfg_save_mem(const struct map_prefs_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    float light_scale = map_prefs_snap_light_scale((double) cfg->light_scale);

    writer_open_form(w, "prefs");
    map_cfg_write_rgba(w, "highlight-tint", cfg->highlight_tint);
    writer_field_u64(w, "gpu-cache-mb", map_prefs_clamp_gpu_mb(cfg->gpu_cache_mb));
    writer_field_u64(w, "autosave-sec", map_prefs_snap_autosave_sec(cfg->autosave_sec));
    writer_field_f64(w, "light-scale", (double) light_scale);
    writer_field_bool(w, "backup-on-save", cfg->backup_on_save);
    writer_field_bool(w, "nonprint-outline", cfg->nonprint_outline);
    writer_close(w);
    return config_commit(&c);
}

bool map_prefs_cfg_save(const struct map_prefs_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_prefs_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("prefs"), strbuf_str(&form_buf));
}
