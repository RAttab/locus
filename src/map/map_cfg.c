/* map_cfg.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// layer template lifecycle & defaults
// -----------------------------------------------------------------------------

static struct map_layer_def map_layer_def_copy(
        const struct map_layer_def *src, uint8_t slot)
{
    return (struct map_layer_def) {
        .name = strbuf_clone(&src->name),
        .shadow_h = map_norm_height(src->shadow_h),
        .slot = slot,
        .visible = src->visible,
        .locked = src->locked,
        .printable = src->printable,
    };
}

void map_layer_def_free(struct map_layer_def *def)
{
    if (!def) return;
    strbuf_free(&def->name);
    *def = (struct map_layer_def) {0};
}

void map_layer_def_arr_free(map_layer_def_arr *defs)
{
    if (!defs) return;
    for (size_t i = 0; i < defs->len; ++i)
        map_layer_def_free(&defs->v[i]);
    arr_free(defs);
}

void map_layer_def_arr_copy(
        map_layer_def_arr *dst, const map_layer_def_arr *src)
{
    assert(dst && src);
    if (dst == src) return;

    map_layer_def_arr_free(dst);
    arr_reserve(dst, src->len);
    for (size_t i = 0; i < src->len; ++i)
        arr_push(dst, map_layer_def_copy(&src->v[i], src->v[i].slot));
}

void map_layer_cfg_default(map_layer_def_arr *out)
{
    assert(out);
    map_layer_def_arr_free(out);

    static const struct
    {
        struct str name;
        double shadow_h;
        uint8_t slot;
        bool printable;
    } defaults[] = {
        { str_lit("Underfloor"), 0.0,      1,  true  },
        { str_lit("Floor"),      0.0,      2,  true  },
        { str_lit("Ground"),     0.0,      3,  true  },
        { str_lit("Low Props"),  0.5,      4,  true  },
        { str_lit("Mid Props"),  1.0,      5,  true  },
        { str_lit("Tall Props"), 2.5,      6,  true  },
        { str_lit("Walls"),      INFINITY, 7,  true  },
        { str_lit("Canopy"),     3.5,      8,  true  },
        { str_lit("Labels"),     0.0,      9,  true  },
        { str_lit("GM Notes"),   0.0,      10, false },
    };

    arr_reserve(out, array_len(defaults));
    for (size_t i = 0; i < array_len(defaults); ++i) {
        arr_push(out, ((struct map_layer_def) {
            .name = strbuf_from(defaults[i].name),
            .shadow_h = defaults[i].shadow_h,
            .slot = defaults[i].slot,
            .visible = true,
            .locked = false,
            .printable = defaults[i].printable,
        }));
    }
}


// -----------------------------------------------------------------------------
// config path & (default-layers ...) codec
// -----------------------------------------------------------------------------

bool map_config_path(struct strbuf *out)
{
    return config_locus_path(out);
}

static bool map_cfg_read_shadow_h(struct reader *in, double *out_h)
{
    if (reader_peek(in) == token_symbol) {
        struct str sym = {0};
        if (!reader_sym(in, &sym)) return false;
        if (!str_eq_ci(sym, str_lit("inf"))) {
            reader_errf(in, "invalid shadow-h symbol '%.*s'", str_fmt_n(sym, 64));
            return false;
        }
        *out_h = INFINITY;
        return reader_close(in);
    }

    double val = 0.0;
    if (!reader_f64(in, &val) || !reader_close(in)) return false;
    if (!map_valid_height(val)) {
        reader_errf(in, "shadow-h out of range: %g", val);
        return false;
    }
    val = map_norm_height(val);

    *out_h = val;
    return true;
}

static bool map_cfg_read_layer(
        struct reader *in, struct map_layer_def *out, uint32_t *used_slots)
{
    *out = (struct map_layer_def) { .visible = true, .printable = true };
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            struct str s = {0};
            if (!reader_str_view(in, &s, &scratch) || !reader_close(in)) return false;
            if (!s.len || str_has_char(s, '\0')) {
                reader_err(in, "invalid layer name");
                return false;
            }
            strbuf_set(&out->name, str_utf8_trunc(s, map_name_max));
        }
        else if (str_eq(key, str_lit("shadow-h"))) {
            if (!map_cfg_read_shadow_h(in, &out->shadow_h)) return false;
        }
        else if (str_eq(key, str_lit("slot"))) {
            uint64_t slot = 0;
            if (!reader_u64(in, &slot) || !reader_close(in)) return false;
            if (slot > map_layer_slots) {
                reader_errf(in, "layer slot out of range: %lu", slot);
                return false;
            }
            out->slot = (uint8_t) slot;
        }
        else if (str_eq(key, str_lit("visible"))) {
            if (!reader_bool(in, &out->visible) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("locked"))) {
            if (!reader_bool(in, &out->locked) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("printable"))) {
            if (!reader_bool(in, &out->printable) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (strbuf_empty(&out->name)) {
        reader_err(in, "layer missing non-empty name");
        return false;
    }

    out->slot = map_claim_slot(used_slots, out->slot);
    return true;
}

static bool map_cfg_read_layers_form(
        struct reader *in, map_layer_def_arr *out)
{
    map_layer_def_arr_free(out);
    uint32_t used_slots = 0;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("layer"))) {
            if (out->len >= map_max_layers) {
                reader_errf(in, "too many default layers (max %zu)", map_max_layers);
                return false;
            }
            locus_cleanup(map_layer_def_free) struct map_layer_def def = {0};
            if (!map_cfg_read_layer(in, &def, &used_slots)) return false;
            arr_push(out, def);
            def = (struct map_layer_def) {0};
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (!out->len) {
        reader_err(in, "default-layers form has no layers");
        return false;
    }
    return true;
}

static bool map_cfg_load_reader(struct reader *in, map_layer_def_arr *out)
{
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("default-layers"))) {
            if (!map_cfg_read_layers_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_layer_cfg_default(out);
        return true;
    }

    map_layer_def_arr_free(out);
    *out = parsed;
    parsed = (map_layer_def_arr) {0};
    return true;
}

bool map_layer_cfg_load_mem(
        map_layer_def_arr *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_layer_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_cfg_load_reader(in, out)) {
        map_layer_cfg_default(out);
        return false;
    }
    return true;
}

bool map_layer_cfg_load(map_layer_def_arr *out, struct str path)
{
    assert(out);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) {
        map_layer_cfg_default(out);
        return false;
    }

    bool exists = false;
    if (!file_stat_regular(path, &exists)) {
        map_layer_cfg_default(out);
        return false;
    }
    if (!exists) {
        map_layer_cfg_default(out);
        return true;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    if (!in || !map_cfg_load_reader(in, out)) {
        map_layer_cfg_default(out);
        return false;
    }
    return true;
}

static bool map_cfg_validate_defs(const map_layer_def_arr *defs)
{
    if (!defs->len || defs->len > map_max_layers) {
        errf("invalid default-layers count: %zu", defs->len);
        return false;
    }

    uint32_t used_slots = 0;
    for (size_t i = 0; i < defs->len; ++i) {
        const struct map_layer_def *d = &defs->v[i];
        if (!map_valid_name(strbuf_str(&d->name))) {
            errf("invalid layer name at index %zu", i);
            return false;
        }
        if (!map_valid_height(d->shadow_h) ||
            (d->shadow_h == 0.0 && signbit(d->shadow_h)))
        {
            errf("invalid shadow-h at index %zu: %g", i, d->shadow_h);
            return false;
        }
        if (d->slot > map_layer_slots) {
            errf("invalid slot at index %zu: %u", i, d->slot);
            return false;
        }
        if (d->slot > 0 && !map_claim_slot(&used_slots, d->slot)) {
            errf("duplicate slot %u in default layers", d->slot);
            return false;
        }
    }
    return true;
}

bool map_layer_cfg_save_mem(const map_layer_def_arr *defs, struct strbuf *out)
{
    assert(defs && out);
    strbuf_clear(out);
    if (!map_cfg_validate_defs(defs)) return false;

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) return false;

    writer_open_form(w, "default-layers");
    for (size_t i = 0; i < defs->len; ++i) {
        const struct map_layer_def *d = &defs->v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "layer");
        writer_field_str(w, "name", strbuf_str(&d->name));

        if (isinf(d->shadow_h) && d->shadow_h > 0.0)
            writer_field_sym(w, "shadow-h", str_lit("inf"));
        else
            writer_field_f64(w, "shadow-h", d->shadow_h);

        writer_field_u64(w, "slot", d->slot);
        writer_field_bool(w, "visible", d->visible);
        writer_field_bool(w, "locked", d->locked);
        writer_field_bool(w, "printable", d->printable);
        writer_close(w);
    }
    writer_close(w);
    return config_commit(&cfg);
}

bool map_layer_cfg_save(const map_layer_def_arr *defs, struct str path)
{
    assert(defs);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_layer_cfg_save_mem(defs, &form_buf)) return false;

    return config_splice_form(path, str_lit("default-layers"), strbuf_str(&form_buf));
}


// -----------------------------------------------------------------------------
// (map-defaults ...) codec
// -----------------------------------------------------------------------------

struct map_defaults_cfg map_defaults_cfg_default(void)
{
    return (struct map_defaults_cfg) {
        .kind = map_grid_square,
        .unit = map_unit_ft,
        .cell_scale = map_grid_default_cell_scale,
        .cell_in = map_grid_default_cell_in,
        .ppi = map_grid_default_ppi,
    };
}

static bool map_defaults_cfg_valid(const struct map_defaults_cfg *cfg)
{
    if (!cfg) return false;
    if (cfg->kind >= map_grid_kind_len) return false;
    if (cfg->unit >= map_unit_len) return false;
    if (!f64_is_pos(cfg->cell_scale)) return false;
    if (!f64_is_pos(cfg->cell_in)) return false;
    if (cfg->ppi < map_grid_min_ppi || cfg->ppi > map_grid_max_ppi) return false;
    return true;
}

struct map_grid map_grid_from_defaults(const struct map_defaults_cfg *cfg)
{
    assert(map_defaults_cfg_valid(cfg));
    struct map_grid g = map_grid_default();
    g.kind = cfg->kind;
    g.unit = cfg->unit;
    g.cell_scale = cfg->cell_scale;
    g.cell_in = cfg->cell_in;
    g.ppi = cfg->ppi;
    return g;
}

static bool map_cfg_read_grid_kind(struct reader *in, enum map_grid_kind *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &s, &scratch) || !reader_close(in)) return false;

    for (enum map_grid_kind k = 0; k < map_grid_kind_len; ++k) {
        if (str_eq_ci(s, map_grid_kind_str(k))) {
            *out = k;
            return true;
        }
    }
    reader_errf(in, "invalid grid kind '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_cfg_read_unit(struct reader *in, enum map_unit *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &s, &scratch) || !reader_close(in)) return false;

    for (enum map_unit u = 0; u < map_unit_len; ++u) {
        if (str_eq_ci(s, map_unit_str(u))) {
            *out = u;
            return true;
        }
    }
    reader_errf(in, "invalid grid unit '%.*s'", str_fmt_n(s, 64));
    return false;
}

static bool map_cfg_read_pos_f64(struct reader *in, const char *field, double *out)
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

static bool map_cfg_read_defaults_form(
        struct reader *in, struct map_defaults_cfg *out)
{
    *out = map_defaults_cfg_default();
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("kind"))) {
            if (!map_cfg_read_grid_kind(in, &out->kind)) return false;
        }
        else if (str_eq(key, str_lit("unit"))) {
            if (!map_cfg_read_unit(in, &out->unit)) return false;
        }
        else if (str_eq(key, str_lit("cell-scale"))) {
            if (!map_cfg_read_pos_f64(in, "cell-scale", &out->cell_scale)) return false;
        }
        else if (str_eq(key, str_lit("cell-in"))) {
            if (!map_cfg_read_pos_f64(in, "cell-in", &out->cell_in)) return false;
        }
        else if (str_eq(key, str_lit("ppi"))) {
            uint64_t ppi = 0;
            if (!reader_u64(in, &ppi) || !reader_close(in)) return false;
            if (ppi < map_grid_min_ppi || ppi > map_grid_max_ppi) {
                reader_errf(in, "ppi out of range: %lu", ppi);
                return false;
            }
            out->ppi = (uint32_t) ppi;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_defaults_load_reader(
        struct reader *in, struct map_defaults_cfg *out)
{
    struct map_defaults_cfg parsed = map_defaults_cfg_default();
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("map-defaults"))) {
            if (!map_cfg_read_defaults_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    *out = found ? parsed : map_defaults_cfg_default();
    return true;
}

bool map_defaults_cfg_load_mem(
        struct map_defaults_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        *out = map_defaults_cfg_default();
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_defaults_load_reader(in, out)) {
        *out = map_defaults_cfg_default();
        return false;
    }
    return true;
}

bool map_defaults_cfg_load(struct map_defaults_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) {
        *out = map_defaults_cfg_default();
        return false;
    }

    bool exists = false;
    if (!file_stat_regular(path, &exists)) {
        *out = map_defaults_cfg_default();
        return false;
    }
    if (!exists) {
        *out = map_defaults_cfg_default();
        return true;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    if (!in || !map_defaults_load_reader(in, out)) {
        *out = map_defaults_cfg_default();
        return false;
    }
    return true;
}

bool map_defaults_cfg_save_mem(
        const struct map_defaults_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);
    if (!map_defaults_cfg_valid(cfg)) {
        err("invalid map_defaults_cfg");
        return false;
    }

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    writer_open_form(w, "map-defaults");
    writer_field_sym(w, "kind", map_grid_kind_str(cfg->kind));
    writer_field_sym(w, "unit", map_unit_str(cfg->unit));
    writer_field_f64(w, "cell-scale", cfg->cell_scale);
    writer_field_f64(w, "cell-in", cfg->cell_in);
    writer_field_u64(w, "ppi", cfg->ppi);
    writer_close(w);
    return config_commit(&c);
}

bool map_defaults_cfg_save(const struct map_defaults_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_defaults_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("map-defaults"), strbuf_str(&form_buf));
}
